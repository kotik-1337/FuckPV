#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""test_pid_tuning.py — T-223 tests for the universal offline PID pipeline v2.

Covers:
  * descriptor completeness L0/L1/L2, preset bridge for the five test-case
    classes (3"/5F/5R/7LR/7R), unknown garage/hexa descriptor with
    unvalidated_regime auto-flags;
  * deterministic BBL/CSV/meta loading, events, overflow/crash/anomaly
    exclusion, gyro sign correction;
  * step/release/rebound, Welch PSD/peak/bands, saturation, I/PID-sum,
    battery current/sag;
  * pipeline PASS on a synthetic poor baseline (coordinate descent improves J
    and passes holdout + descriptor-perturbation generalization), blocked L0,
    blocked <3 sessions, low_sample, L1 fallback/conservative mode, descriptor
    conflict, deterministic JSON independent of PYTHONHASHSEED, CLI (analyze,
    A/B, descriptor-from-preset), no descriptor-class branching.
"""
from __future__ import annotations

import argparse
import ast
import copy
import json
import math
import os
import subprocess
import sys
import tempfile
from pathlib import Path

checks = 0
fails = 0


def check(cond, msg):
    global checks, fails
    checks += 1
    if not cond:
        fails += 1
        print(f"FAIL: {msg}")


def run_cli(tool: Path, args: list[str], env_extra: dict | None = None):
    env = dict(os.environ)
    if env_extra:
        env.update(env_extra)
    return subprocess.run([sys.executable, str(tool)] + args, capture_output=True,
                          text=True, encoding="utf-8", errors="replace", env=env)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--repo-root", required=True)
    ap.add_argument("--tool", required=True)
    ap.add_argument("--workdir", default=None)
    a = ap.parse_args()
    repo = Path(a.repo_root)
    tool = Path(a.tool)
    work = Path(a.workdir) if a.workdir else Path(tempfile.mkdtemp(prefix="pid_tuning_test_"))
    work.mkdir(parents=True, exist_ok=True)
    sys.path.insert(0, str(repo / "tools"))

    from pid_tuning import config as cfgmod
    from pid_tuning import descriptor as descm
    from pid_tuning import logio, metrics as met, pipeline, plant as plantmod, synth
    from pid_tuning import evaluator as evmod

    # ------------------------------------------------------------------
    # 1. Descriptors, completeness, preset bridge (5 test cases), garage
    # ------------------------------------------------------------------
    d2 = synth.make_descriptor_l1_l2()
    c2 = descm.completeness(d2)
    check(c2["level"] == "L2", f"L2 descriptor level {c2['level']} missing={c2['missing_l2']}")
    check(not c2["auto_flags"], f"L2 auto_flags {c2['auto_flags']}")
    d1 = synth.make_l1_descriptor()
    c1 = descm.completeness(d1)
    check(c1["level"] == "L1", f"L1 descriptor level {c1['level']} missing_l1={c1['missing_l1']}")
    d0 = {"descriptor_version": 1, "id": "broken"}
    c0 = descm.completeness(d0)
    check(c0["level"] == "L0", f"L0 descriptor level {c0['level']}")
    check("mass_dry_kg" in c0["missing_l1"] and "motors" in c0["missing_l1"],
          "L0 missing fields not reported")
    cnone = descm.completeness(None)
    check(cnone["level"] == "L0" and cnone["unvalidated_regime"], "missing descriptor not L0")

    garage = synth.make_garage_descriptor()
    cg = descm.completeness(garage)
    check(cg["level"] == "L2", f"garage descriptor level {cg['level']} {cg['missing_l1']}")
    check(cg["unvalidated_regime"], "garage descriptor not flagged unvalidated_regime")
    for fl in ("frame_type:ducted", "motor_count:6", "chemistry:liion_hv_test"):
        check(fl in cg["auto_flags"], f"garage auto_flag missing {fl}: {cg['auto_flags']}")

    presets = [
        "drone_3_cinewhoop.json", "drone_5_freestyle.json", "drone_5_racing.json",
        "drone_7_longrange.json", "drone_7_racing.json",
    ]
    for pf in presets:
        raw = json.loads((repo / "presets" / pf).read_text(encoding="utf-8"))
        desc = descm.descriptor_from_preset(raw, preset_id=pf[:-5])
        comp = descm.completeness(desc)
        check(comp["level"] == "L2", f"preset {pf} level {comp['level']} {comp['missing_l2']}")
        pl = plantmod.derive_plant(desc)
        check(pl.get("valid"), f"preset {pf} plant invalid")
        if pl.get("valid"):
            check(pl["twr"] > 1.0, f"preset {pf} twr {pl['twr']}")
            check(pl["i_limit_burst_a"] > 0 and pl["alpha_max_rad_s2"][0] > 0,
                  f"preset {pf} limits invalid")
        check(desc.get("class") == raw.get("class"), f"preset {pf} class label lost")

    # ------------------------------------------------------------------
    # 2. Synthetic sessions: BBL + CSV + meta, loading, events/anomalies
    # ------------------------------------------------------------------
    profile_good = synth.make_profile(
        pid_p=[36, 38, 58], pid_i=[66, 70, 16], pid_d=[50, 56, 54],
        pid_ff=[104, 108, 120], d_min=[42, 46, 0], tpa_rate_pct=24,
        anti_gravity_gain=60, iterm_relax_cutoff_hz=16)
    profile_bad = synth.make_profile(
        pid_p=[60, 62, 85], pid_i=[60, 64, 16], pid_d=[28, 30, 30],
        pid_ff=[150, 155, 150], d_min=[30, 34, 0], tpa_rate_pct=40,
        anti_gravity_gain=60, iterm_relax_cutoff_hz=16)
    cfg = cfgmod.default_config()
    cfg_fast = cfgmod.default_config({
        "search": {"max_evals": 0},
        "evaluator": {"scenario_max_s": 1.4},
    })

    sdir_good = work / "sessions_good"
    tr_good = synth.write_session(sdir_good, d2, profile_good, session_id="s1",
                                  role="validation", duration_s=2.6)
    sess_good = logio.load_session(sdir_good / "s1")
    check(sess_good["sources"]["bbl"] and sess_good["sources"]["csv"], "session sources")
    check(len(sess_good["t"]) == len(tr_good["t"]), "session length mismatch")
    check(sess_good["has_setpoint"] and sess_good["has_vbat"] and sess_good["has_ibat"]
          and sess_good["has_pid_terms"], f"session channels {sess_good}")
    # BBL values round-trip (gyro, setpoint, vbat, ibat, motor)
    m_good = met.analyze_session(sess_good, d2, profile_good, cfg)
    check(m_good["available"], "metrics unavailable on good session")
    check(len(m_good["step"]["events"]) >= 5,
          f"step events n={len(m_good['step']['events'])}")
    check(len(m_good["release"]["events"]) >= 5,
          f"release events n={len(m_good['release']['events'])}")
    check(m_good["step"]["stats"]["os_pct"]["median"] > 5.0,
          "step overshoot not detected")
    check(m_good["release"]["stats"]["rebound_ratio_pct"]["median"] > 0.0,
          "release rebound not detected")
    check(m_good["saturation"]["top_sat_high_frac"] >= 0.0, "saturation missing")
    check(m_good["battery"]["has_ibat"] and m_good["battery"]["ibat_peak_a"] > 0,
          "ibat metrics missing")
    check(m_good["battery"]["has_vbat"] and m_good["battery"]["vbat_min_v"] < m_good["battery"]["vbat_max_v"],
          "vbat metrics missing")
    check(m_good["battery"]["sag_p99_v"] > 0.0, "sag metric missing")
    check(abs(m_good["battery"]["cell_v_min_v"] * 6.0 - m_good["battery"]["vbat_min_v"]) < 1e-3,
          "cell_v_min scaling")
    check(m_good["psd"]["summary"]["available"], "PSD unavailable")
    check(not m_good["psd"]["summary"]["has_peak"],
          f"unexpected peak in quiet synthetic session: {m_good['psd']['summary']}")

    # metrics deterministic
    m_good2 = met.analyze_session(logio.load_session(sdir_good / "s1"), d2, profile_good, cfg)
    check(json.dumps(m_good, sort_keys=True) == json.dumps(m_good2, sort_keys=True),
          "metrics not deterministic")

    # sign correction: invert gyro and verify signs/metrics stay consistent
    sess_inv = copy.deepcopy(sess_good)
    sess_inv["gyro_dps"] = [[-x for x in row] for row in sess_good["gyro_dps"]]
    m_inv = met.analyze_session(sess_inv, d2, profile_good, cfg)
    check(m_inv["sign_correction"] == [-1, -1, -1],
          f"sign correction {m_inv.get('sign_correction')}")
    check(abs(m_inv["step"]["stats"]["os_pct"]["median"]
              - m_good["step"]["stats"]["os_pct"]["median"]) < 5.0,
          "sign-corrected step OS differs")

    # I-term / PID-sum near-limit with artificially tight profile limits
    tight = copy.deepcopy(profile_good)
    tight["iterm_limit"] = 5.0
    tight["pid_sum_limit"] = 20.0
    tight["pid_sum_limit_yaw"] = 20.0
    m_tight = met.analyze_session(sess_good, d2, tight, cfg)
    check(m_tight["iterm"]["near_frac_max"] > 0.0, "I near-limit not measured")
    check(m_tight["pidsum"]["near_frac_max"] > 0.0, "PID-sum near-limit not measured")

    # crashes / overflow rows / anomaly episode
    sdir_ev = work / "sessions_events"
    ev_marks = [f"@{int(tr_good['t'][i]*1000)}:crash" for i in range(1)]
    synth.write_session(sdir_ev, d2, profile_good, session_id="ev", role="validation",
                        duration_s=2.6, events=ev_marks)
    sess_ev = logio.load_session(sdir_ev / "ev")
    check(any("crash" in e["text"] for e in sess_ev["events"]),
          f"CSV crash event not parsed: {sess_ev['events'][:3]}")
    m_ev = met.analyze_session(sess_ev, d2, profile_good, cfg)
    check(m_ev["clean_rows"] < m_good["clean_rows"] - 150,
          "crash window not excluded")
    # overflow rows: sparse (<0.5%) excluded individually; dense (>0.5%) anomaly episode
    sparse = {1000 + k: 0x80 for k in range(5)}
    synth.write_session(sdir_ev, d2, profile_good, session_id="ov_sparse",
                        role="validation", duration_s=2.6, status_override=sparse)
    m_sp = met.analyze_session(logio.load_session(sdir_ev / "ov_sparse"), d2, profile_good, cfg)
    check(m_sp["overflow"]["rows"] == 5, f"overflow rows {m_sp['overflow']['rows']}")
    check(not m_sp["anomaly_episode"], "sparse overflow flagged anomaly episode")
    dense = {800 + k: 0x80 for k in range(40)}
    synth.write_session(sdir_ev, d2, profile_good, session_id="ov_dense",
                        role="validation", duration_s=2.6, status_override=dense)
    m_dn = met.analyze_session(logio.load_session(sdir_ev / "ov_dense"), d2, profile_good, cfg)
    check(m_dn["anomaly_episode"], "dense overflow not flagged anomaly episode")
    check("overflow_rate" in m_dn["anomalies"], f"anomaly reasons {m_dn['anomalies']}")

    # PSD/peak synthetic: 60 Hz narrow band + deterministic noise
    rng = met.DeterministicRng(777)
    fs = 1000.0
    N = 4096
    sig_noise = [(rng.random() * 2 - 1) * 1.0 for _ in range(N)]
    sig_sine = [sig_noise[i] + 40.0 * math.sin(2 * math.pi * 60.0 * i / fs) for i in range(N)]
    freqs, psd, nper = met.welch_psd([sig_noise], fs, 1.0, 0.5)
    check(nper == 1024, f"Welch nper {nper}")
    floor_n = met.median([psd[k] for k, f in enumerate(freqs) if 20 <= f <= 500])
    check(not met.detect_peaks(freqs, psd, floor_n, 15.0, 10.0, 3.0),
          "false peak on white noise")
    freqs_s, psd_s, _ = met.welch_psd([sig_sine], fs, 1.0, 0.5)
    floor_s = met.median([psd_s[k] for k, f in enumerate(freqs_s) if 20 <= f <= 500])
    peaks = met.detect_peaks(freqs_s, psd_s, floor_s, 15.0, 10.0, 3.0)
    check(peaks and abs(peaks[0]["freq_hz"] - 60.0) <= 2.0,
          f"sine peak not found: {peaks}")
    rms_band = met.band_rms(freqs_s, psd_s, 55.0, 65.0)
    check(abs(rms_band - 40.0 / math.sqrt(2.0)) < 6.0, f"band rms {rms_band}")

    # ------------------------------------------------------------------
    # 3. Pipeline: PASS on poor baseline, blocked/L0/L1/conflict/low sample
    # ------------------------------------------------------------------
    def make_three(base: Path, desc, prof, duration=2.6, role_names=("train", "validation", "holdout")):
        for role in role_names:
            synth.write_session(base, desc, prof, session_id=role, role=role,
                                duration_s=duration)

    sdir_bad = work / "sessions_bad"
    make_three(sdir_bad, d2, profile_bad, duration=2.6)
    sess_bad = logio.load_sessions_dir(sdir_bad)
    rep_pass = pipeline.run_analysis(d2, sess_bad, profile_bad, cfg)
    check(rep_pass["verdict"] == "PASS",
          f"poor baseline verdict {rep_pass['verdict']} reasons={rep_pass.get('verdict_reasons')}")
    crit = rep_pass["criteria"]
    check(crit["P0_data"]["passed"] and crit["P2_hard_constraints"]["passed"]
          and crit["P3_improvement"]["passed"] and crit["P4_holdout"]["passed"]
          and crit["P5_generalization"]["passed"], "PASS criteria mismatch")
    check(crit["P6_integration"]["passed"] is None and
          crit["P6_integration"]["status"] == "pending_T-224", "P6 status")
    sj = rep_pass["search"]
    check(0 < sj["evaluations"] <= cfg["search"]["max_evals"], f"evals {sj['evaluations']}")
    check(sj["j_candidate_val"]["value"] < sj["j_baseline_val"]["value"] * (1.0 - cfg["pass"]["delta_improve"]),
          "J did not improve by required delta")
    check(len(sj["delta_parameters"]) > 0, "no delta parameters")
    check(len(rep_pass["generalization"]["perturbations"]) >= 2, "no perturbations")
    check(rep_pass["schema_version"] == "pid_algorithm_v2", "schema version")
    md = pipeline.render_markdown(rep_pass)
    check("Вердикт" in md and "PASS" in md and "coordinate descent" in md, "markdown report")

    # canonical JSON deterministic
    j1 = pipeline.canonical_json(rep_pass)
    rep_pass2 = pipeline.run_analysis(d2, logio.load_sessions_dir(sdir_bad), profile_bad, cfg)
    j2 = pipeline.canonical_json(rep_pass2)
    check(j1 == j2, "pipeline JSON not deterministic across runs")

    # blocked L0
    rep_l0 = pipeline.run_analysis(d0, sess_bad[:1], profile_bad, cfg)
    check(rep_l0["verdict"] == "blocked", f"L0 verdict {rep_l0['verdict']}")
    check(any("L0" in r for r in rep_l0.get("blocked_reasons", [])), "L0 reason missing")
    check(rep_l0["descriptor"]["completeness"]["level"] == "L0", "L0 completeness")

    # blocked <3 sessions
    sdir_one = work / "sessions_one"
    synth.write_session(sdir_one, d2, profile_good, session_id="only", role="train",
                        duration_s=2.6)
    sess_one = logio.load_sessions_dir(sdir_one)
    rep_one = pipeline.run_analysis(d2, sess_one, profile_good, cfg_fast)
    check(rep_one["verdict"] == "blocked", f"<3 sessions verdict {rep_one['verdict']}")
    check(any("valid_sessions" in r for r in rep_one.get("verdict_reasons", [])
              + rep_one["criteria"]["P0_data"]["reasons"]), "<3 sessions reason missing")

    # L1 fallback conservative mode
    sdir_l1 = work / "sessions_l1"
    make_three(sdir_l1, d1, profile_good, duration=2.0)
    sess_l1 = logio.load_sessions_dir(sdir_l1)
    cfg_l1 = cfgmod.default_config({"search": {"max_evals": 2},
                                    "evaluator": {"scenario_max_s": 1.6}})
    rep_l1 = pipeline.run_analysis(d1, sess_l1, profile_good, cfg_l1)
    check(rep_l1["descriptor"]["completeness"]["level"] == "L1", "L1 completeness report")
    check(rep_l1["meta"]["conservative_mode"] is True, "L1 conservative mode")
    check(rep_l1["plant"]["estimated_fields"] is True, "L1 plant estimated_fields")
    check(bool(rep_l1["plant"]["warnings"]), "L1 plant warnings missing")
    check(rep_l1["verdict"] != "blocked", f"L1 verdict blocked unexpectedly: {rep_l1['verdict_reasons']}")

    # garage / unknown class descriptor runs through the same pipeline
    sdir_g = work / "sessions_garage"
    for role in ("train", "validation", "holdout"):
        synth.write_session(sdir_g, garage, profile_good, session_id=role, role=role,
                            duration_s=1.8)
    sess_g = logio.load_sessions_dir(sdir_g)
    cfg_g = cfgmod.default_config({"search": {"max_evals": 2},
                                   "evaluator": {"scenario_max_s": 1.5}})
    rep_g = pipeline.run_analysis(garage, sess_g, profile_good, cfg_g)
    check(rep_g["verdict"] in ("PASS", "inconclusive", "blocked", "physically_limited"),
          f"garage verdict {rep_g.get('verdict')}")
    check(rep_g["descriptor"]["completeness"]["unvalidated_regime"] is True,
          "garage unvalidated_regime not propagated")
    check(rep_g["meta"]["conservative_mode"] is True, "garage conservative mode")
    check(rep_g["descriptor"]["label_class"] == "brand_new_garage_hex",
          "garage label class not preserved for report")

    # descriptor conflict: battery limit much lower than measured current
    d_conf = copy.deepcopy(d2)
    d_conf["battery"] = dict(d_conf["battery"], c_rate_max=3.0, c_rate_burst=4.0)
    d_conf["id"] = "conflict_desc"
    rep_c = pipeline.run_analysis(d_conf, sess_bad, profile_bad, cfg_fast)
    check(any(c["code"] == "descriptor_conflict_current"
              for c in rep_c["constraints"]["descriptor_conflicts"]),
          f"conflict not detected: {rep_c['constraints']['descriptor_conflicts']}")
    check(rep_c["meta"]["conservative_mode"] is True, "conflict not conservative")
    check(rep_c["verdict"] != "PASS", "conflict must not PASS")

    # low_sample: short sessions produce insufficient step/release events
    sdir_low = work / "sessions_low"
    for role in ("train", "validation", "holdout"):
        synth.write_session(sdir_low, d2, profile_good, session_id=role, role=role,
                            duration_s=1.15)
    sess_low = logio.load_sessions_dir(sdir_low)
    m_low = met.analyze_session(sess_low[1], d2, profile_good, cfg)
    check(not m_low.get("available", True) or m_low["step"]["stats"]["os_pct"]["n"] < 5,
          f"low_sample fixture unexpectedly rich: {m_low.get('step', {}).get('stats')}")
    rep_low = pipeline.run_analysis(d2, sess_low, profile_good, cfg_fast)
    check(rep_low["verdict"] in ("inconclusive", "blocked"),
          f"low sample verdict {rep_low['verdict']}")
    if rep_low["verdict"] == "inconclusive":
        check("low_sample" in rep_low.get("verdict_reasons", []),
              f"low_sample reason missing: {rep_low.get('verdict_reasons')}")

    # no class branching: same numeric descriptor, different class/name labels
    d_a = copy.deepcopy(d2)
    d_b = copy.deepcopy(d2)
    d_a["class"] = "alpha_class"; d_a["name"] = "Alpha"
    d_b["class"] = "beta_class"; d_b["name"] = "Beta"
    sdir_ab = work / "sessions_class"
    make_three(sdir_ab, d_a, profile_good, duration=1.8)
    sess_ab = logio.load_sessions_dir(sdir_ab)
    cfg_ab = cfgmod.default_config({"search": {"max_evals": 0},
                                    "evaluator": {"scenario_max_s": 1.5}})
    ra = pipeline.run_analysis(d_a, sess_ab, profile_good, cfg_ab)
    rb = pipeline.run_analysis(d_b, sess_ab, profile_good, cfg_ab)
    check(ra["verdict"] == rb["verdict"], "class label changed verdict")
    check(ra["deficits"] == rb["deficits"], "class label changed deficits")
    check(ra["search"]["j_candidate_val"] == rb["search"]["j_candidate_val"],
          "class label changed J")
    check(ra["criteria"]["P3_improvement"] == rb["criteria"]["P3_improvement"],
          "class label changed criteria")
    check(ra["search"]["candidate_metrics_validation"]
          == rb["search"]["candidate_metrics_validation"],
          "class label changed metrics summary")

    # AST guard: algorithmic modules never read descriptor class/name keys
    def label_key_reads(src: str) -> list[str]:
        tree = ast.parse(src)
        bad = []
        keys = ("class", "name", "frame_type")
        for node in ast.walk(tree):
            if isinstance(node, ast.Subscript) and isinstance(node.value, ast.Name) \
                    and "desc" in node.value.id.lower() \
                    and isinstance(node.slice, ast.Constant) and node.slice.value in keys:
                bad.append(str(node.slice.value))
            if isinstance(node, ast.Call) and isinstance(node.func, ast.Attribute) \
                    and node.func.attr == "get" and node.args \
                    and isinstance(node.args[0], ast.Constant) \
                    and node.args[0].value in keys:
                # allow only explicit report-label reads in pipeline (not checked here)
                base = node.func.value
                if not (isinstance(base, ast.Name) and base.id == "dd"):
                    bad.append(str(node.args[0].value))
        return bad
    for mod_name in ("config.py", "plant.py", "metrics.py", "evaluator.py", "logio.py"):
        txt = (repo / "tools" / "pid_tuning" / mod_name).read_text(encoding="utf-8")
        bad = label_key_reads(txt)
        check(not bad, f"{mod_name} accesses label/class keys: {bad}")
    ptxt = (repo / "tools" / "pid_tuning" / "pipeline.py").read_text(encoding="utf-8")
    check(ptxt.count('descriptor.get("class")') == 1
          and 'label_class' in ptxt, "pipeline class access outside report label")
    cfg_txt = (repo / "tools" / "pid_tuning" / "config.py").read_text(encoding="utf-8")
    for forbidden in ("5in", "7in", "3in", "cinewhoop", "longrange", "racing"):
        check(forbidden not in cfg_txt.lower(), f"class-like constant in config: {forbidden}")

    # ------------------------------------------------------------------
    # 4. CLI: descriptor-from-preset, analyze determinism, A/B, errors
    # ------------------------------------------------------------------
    out_desc = work / "cli_desc.json"
    r = run_cli(tool, ["descriptor-from-preset", "--preset",
                       str(repo / "presets" / "drone_5_freestyle.json"),
                       "--out", str(out_desc), "--id", "cli_preset5"])
    check(r.returncode == 0 and out_desc.exists(), f"CLI descriptor-from-preset: {r.stderr}")
    if out_desc.exists():
        dd = json.loads(out_desc.read_text(encoding="utf-8"))
        check(descm.completeness(dd)["level"] == "L2", "CLI descriptor level")
        check(dd["id"] == "cli_preset5", "CLI descriptor id")
    rbad = run_cli(tool, ["descriptor-from-preset", "--preset", str(work / "missing.json")])
    check(rbad.returncode != 0, "CLI missing preset must fail")

    # input dir for CLI analyze: descriptor + sessions + profile
    inp = work / "cli_input"
    (inp / "sessions").mkdir(parents=True, exist_ok=True)
    (inp / "descriptor.json").write_text(json.dumps(d2, sort_keys=True), encoding="utf-8")
    (inp / "profile.json").write_text(json.dumps(profile_bad, sort_keys=True), encoding="utf-8")
    for s in sess_bad:
        # reuse already written session directories via load+write? copy files
        src = Path(s["path"])
        dst = inp / "sessions" / s["id"]
        dst.mkdir(parents=True, exist_ok=True)
        for fn in ("meta.json", "flight.bbl", "flight.csv", "manifest.json"):
            if (src / fn).exists():
                (dst / fn).write_bytes((src / fn).read_bytes())
    out_json = work / "cli_report_a.json"
    out_md = work / "cli_report_a.md"
    r1 = run_cli(tool, ["analyze", "--input", str(inp), "--out", str(out_json),
                        "--md", str(out_md), "--max-evals", "0"],
                 env_extra={"PYTHONHASHSEED": "1"})
    out_json_b = work / "cli_report_b.json"
    r2 = run_cli(tool, ["analyze", "--input", str(inp), "--out", str(out_json_b),
                        "--max-evals", "0"],
                 env_extra={"PYTHONHASHSEED": "987"})
    check(r1.returncode == 0, f"CLI analyze failed: {r1.stderr}")
    check(r2.returncode == 0, f"CLI analyze second failed: {r2.stderr}")
    check(out_json.exists() and out_md.exists(), "CLI reports not written")
    if out_json.exists() and out_json_b.exists():
        txt1 = out_json.read_text(encoding="utf-8")
        txt2 = out_json_b.read_text(encoding="utf-8")
        check(txt1 == txt2, "CLI JSON differs across PYTHONHASHSEED")
        rep_cli = json.loads(txt1)
        check(rep_cli["schema_version"] == "pid_algorithm_v2", "CLI schema")
        check("Вердикт" in out_md.read_text(encoding="utf-8"), "CLI md report")
    rver = run_cli(tool, ["analyze", "--input", str(inp), "--algorithm-version", "v1"])
    check(rver.returncode == 2, f"unsupported algorithm version exit {rver.returncode}")
    rmiss = run_cli(tool, ["analyze", "--input", str(work / "nope")])
    check(rmiss.returncode != 0, "missing input must fail")

    # A/B CLI
    pa = work / "profile_a.json"
    pb = work / "profile_b.json"
    pa.write_text(json.dumps(profile_bad, sort_keys=True), encoding="utf-8")
    pb_out = copy.deepcopy(profile_bad)
    pb_out["pid_p"] = [56.0, 58.0, 80.0]
    pb.write_text(json.dumps(pb_out, sort_keys=True), encoding="utf-8")
    ab_out = work / "ab_report.json"
    rab = run_cli(tool, ["ab", "--descriptor", str(inp / "descriptor.json"),
                         "--sessions", str(inp / "sessions"),
                         "--profile-a", str(pa), "--profile-b", str(pb),
                         "--out", str(ab_out)])
    check(rab.returncode == 0 and ab_out.exists(), f"CLI ab failed: {rab.stderr}")
    if ab_out.exists():
        abj = json.loads(ab_out.read_text(encoding="utf-8"))
        check(abj["schema_version"] == "pid_ab_v2", "AB schema")
        check(abj["verdict"] in ("PASS", "inconclusive", "blocked"), "AB verdict")

    # metrics CLI
    met_out = work / "metrics.json"
    rmet = run_cli(tool, ["metrics", "--input", str(inp), "--out", str(met_out)])
    check(rmet.returncode == 0 and met_out.exists(), f"CLI metrics failed: {rmet.stderr}")
    if met_out.exists():
        mj = json.loads(met_out.read_text(encoding="utf-8"))
        check(mj["schema_version"] == "pid_metrics_v2" and mj["combined"]["available"],
              "metrics CLI schema/availability")

    # ------------------------------------------------------------------
    # 5. Five preset test cases through the universal pipeline (no class branch)
    # ------------------------------------------------------------------
    for pf in presets:
        raw = json.loads((repo / "presets" / pf).read_text(encoding="utf-8"))
        desc = descm.descriptor_from_preset(raw, preset_id=pf[:-5])
        sdir_p = work / f"sessions_{pf[:-5]}"
        for role in ("train", "validation", "holdout"):
            synth.write_session(sdir_p, desc, profile_good, session_id=role, role=role,
                                duration_s=1.6)
        sess_p = logio.load_sessions_dir(sdir_p)
        cfg_p = cfgmod.default_config({"search": {"max_evals": 0},
                                       "evaluator": {"scenario_max_s": 1.4}})
        rep_p = pipeline.run_analysis(desc, sess_p, profile_good, cfg_p)
        check(rep_p["schema_version"] == "pid_algorithm_v2", f"{pf} schema")
        check(rep_p["descriptor"]["completeness"]["level"] == "L2", f"{pf} completeness")
        check(rep_p["verdict"] in ("PASS", "inconclusive", "blocked", "physically_limited"),
              f"{pf} verdict {rep_p.get('verdict')}")

    # ------------------------------------------------------------------
    # 6. T-225 regression tests: BBL high-res units/signs, motors, multi-segment,
    #    roles.json, OCV sag, scenario window selection, constraint feasibility
    # ------------------------------------------------------------------
    tr_hi = synth.write_session(work / "hi_src", d2, profile_good, session_id="s",
                                role="validation", duration_s=1.6)
    hi_bbl = work / "hi.bbl"
    synth.write_bbl(hi_bbl, tr_hi, minthrottle=1070, maxthrottle=2000,
                    high_resolution=True)
    bbl_hi = logio.read_bbl_trace(hi_bbl)
    max_g_err = max(abs(bbl_hi["gyro_dps"][k][a] - tr_hi["gyro_dps"][k][a])
                    for k in range(0, len(tr_hi["t"]), 97) for a in range(3))
    max_sp_err = max(abs(bbl_hi["setpoint_dps"][k][a] - tr_hi["setpoint_dps"][k][a])
                     for k in range(0, len(tr_hi["t"]), 97) for a in range(3))
    max_m_err = max(abs(bbl_hi["motors"][k][a] - tr_hi["motors"][k][a])
                    for k in range(0, len(tr_hi["t"]), 97) for a in range(4))
    check(max_g_err < 0.06, f"high-res gyro roundtrip err {max_g_err}")
    check(max_sp_err < 0.06, f"high-res setpoint roundtrip err {max_sp_err}")
    check(max_m_err < 0.003, f"motor normalization roundtrip err {max_m_err}")
    check(abs(bbl_hi["rc"][10][2] - tr_hi["rc"][10][2]) < 0.06, "high-res rc throttle")
    # merged synthetic BBL/CSV alignment offset is ~0
    check(abs(float(sess_good.get("bbl_csv_offset_s") or 0.0)) < 0.01,
          f"bbl/csv offset nonzero: {sess_good.get('bbl_csv_offset_s')}")

    # multi-segment session + roles.json
    seed2 = work / "seg2_seed"
    synth.write_session(seed2, d2, profile_good, session_id="s2", role="train",
                        duration_s=1.2)
    mdir = work / "sessions_multi" / "multi"
    mdir.mkdir(parents=True, exist_ok=True)
    for fn in ("flight.bbl", "flight.csv"):
        (mdir / fn).write_bytes((sdir_good / "s1" / fn).read_bytes())
    for fn in ("flight.bbl", "flight.csv"):
        (mdir / fn.replace(".", "_2.", 1)).write_bytes((seed2 / "s2" / fn).read_bytes())
    meta_m = json.loads((sdir_good / "s1" / "meta.json").read_text(encoding="utf-8"))
    meta_m.pop("role", None)
    meta_m["segments"] = 2
    meta_m["segments_detail"] = [
        {"index": 1, "csv_file": "flight.csv", "bbl_file": "flight.bbl",
         "end_reason": "restart", "closed": True},
        {"index": 2, "csv_file": "flight_2.csv", "bbl_file": "flight_2.bbl",
         "end_reason": "disarm", "closed": True},
    ]
    (mdir / "meta.json").write_text(json.dumps(meta_m, sort_keys=True), encoding="utf-8")
    (work / "sessions_multi" / "roles.json").write_text(json.dumps(
        {"multi-s1": "train", "multi-s2": "validation"}, sort_keys=True), encoding="utf-8")
    sm = logio.load_sessions_dir(work / "sessions_multi")
    check([s["id"] for s in sm] == ["multi-s1", "multi-s2"], f"multi ids {[s['id'] for s in sm]}")
    check([s["role"] for s in sm] == ["train", "validation"], f"multi roles {[s['role'] for s in sm]}")
    check(all(s["role_source"] == "roles.json" for s in sm), "roles.json source")
    check(sm[0]["segment_end_reason"] == "restart" and sm[1]["segment_end_reason"] == "disarm",
          "segment end reasons")

    # OCV-referenced sag (real-log path) vs session-max fallback
    sess_ocv = copy.deepcopy(sess_good)
    n_ocv = len(sess_ocv["t"])
    bat_desc = d2["battery"]
    cells_s = float(bat_desc["cells_series"])
    ibat_ocv = []
    vbat_ocv = []
    soc_ocv = []
    r_test = 0.005
    for i in range(n_ocv):
        s_i = 1.0 - 0.2 * i / max(1, n_ocv - 1)
        cur_i = 2.0 + (70.0 if (i % 500) < 80 else 0.0)
        ocv = met._ocv_cell_at_soc(bat_desc, s_i) * cells_s
        soc_ocv.append(s_i)
        ibat_ocv.append(cur_i)
        vbat_ocv.append(ocv - cur_i * r_test)
    sess_ocv["soc"] = soc_ocv
    sess_ocv["ibat_a"] = ibat_ocv
    sess_ocv["vbat_v"] = vbat_ocv
    m_ocv = met.analyze_session(sess_ocv, d2, profile_good, cfg)
    check(m_ocv["battery"].get("sag_reference") == "ocv_soc",
          f"OCV sag reference {m_ocv['battery'].get('sag_reference')}")
    exp_sag = met.quantile(ibat_ocv, 0.99) * r_test
    check(abs(m_ocv["battery"]["sag_p99_v"] - exp_sag) < 0.02,
          f"OCV sag {m_ocv['battery']['sag_p99_v']} vs {exp_sag}")
    check(m_good["battery"].get("sag_reference") == "session_max", "fallback sag reference")

    # scenario window picks the active region, not the first seconds
    n_sw = 4000
    t_sw = [i * 0.001 for i in range(n_sw)]
    sp_sw = [[0.0, 0.0, 0.0] for _ in range(n_sw)]
    for i in range(n_sw):
        if 2500 <= i < 2950:
            sp_sw[i] = [220.0 if i < 2600 else 0.0, 0.0, 0.0]
    rc_sw = [[1500.0, 1500.0, 1500.0, 1500.0] for _ in range(n_sw)]
    sess_sw = {"t": t_sw, "setpoint_dps": sp_sw, "rc": rc_sw,
               "throttle_us": [1500.0] * n_sw, "has_setpoint": True, "armed": [1] * n_sw}
    cfg_sw = cfgmod.default_config({"evaluator": {"scenario_max_s": 0.8}})
    scen_sw = pipeline._pick_scenario_window(sess_sw, cfg_sw)
    check(scen_sw is not None and scen_sw.get("window_end_s", 0.0) >= 2.5
          and scen_sw.get("window_start_s", 0.0) >= 1.0,
          f"scenario window not active region: {scen_sw and (scen_sw.get('window_start_s'), scen_sw.get('window_end_s'))}")

    # constraint feasibility relative to an infeasible baseline
    bf = [{"code": "H2_iterm_baseline", "candidate": 0.01, "limit": 0.005}]
    check(pipeline._fails_acceptable([{"code": "H2_iterm_baseline", "candidate": 0.008, "limit": 0.005}], bf),
          "constraint improvement rejected")
    check(not pipeline._fails_acceptable([{"code": "H2_iterm_baseline", "candidate": 0.012, "limit": 0.005}], bf),
          "constraint worsening accepted")
    check(not pipeline._fails_acceptable([{"code": "H1_new_fail", "candidate": 1, "limit": 0}], bf),
          "new constraint fail accepted")

    # profile provenance check against BBL header snapshot
    sess_ph = {"id": "ph", "bbl_profile": {"pid_p": [36.0, 38.0, 58.0],
                                           "pid_i": [66.0, 70.0, 16.0]}}
    ph_ok = pipeline._profile_header_check(profile_good, [sess_ph], [{"valid": True}])
    check(ph_ok["matched"] and ph_ok["checked_sessions"] == 1, "profile header matched")
    prof_mm = copy.deepcopy(profile_good)
    prof_mm["pid_p"][0] = 40.0
    ph_bad = pipeline._profile_header_check(prof_mm, [sess_ph], [{"valid": True}])
    check(not ph_bad["matched"] and ph_bad["mismatches"], "profile header mismatch not detected")

    # ------------------------------------------------------------------
    # 7. T-005 pass 2: v2.3 multi-window validation, train-only calibration,
    #    I-term relax, scenario window list
    # ------------------------------------------------------------------
    from pid_tuning import EVALUATOR_VERSION, PLANT_MODEL_VERSION
    check(EVALUATOR_VERSION == "pid_offline_model_v2.4", f"evaluator version {EVALUATOR_VERSION}")
    check(PLANT_MODEL_VERSION == "pid_plant_v2.3", f"plant version {PLANT_MODEL_VERSION}")
    check(int(cfgmod.DEFAULT_CONFIG["evaluator"].get("scenario_windows", 0)) >= 3,
          "default scenario_windows < 3")
    check("calibration" in rep_pass and "validation_windows" in rep_pass,
          "report missing calibration/validation_windows")

    # multi-window deterministic non-overlapping selection
    n_mw = 6000
    t_mw = [i * 0.001 for i in range(n_mw)]
    sp_mw = [[0.0, 0.0, 0.0] for _ in range(n_mw)]
    for i in range(n_mw):
        if 600 <= i < 1100:
            sp_mw[i] = [220.0 if i < 750 else 0.0, 0.0, 0.0]
        elif 3600 <= i < 4100:
            sp_mw[i] = [0.0, -180.0 if i < 3750 else 0.0, 0.0]
    rc_mw = [[1500.0, 1500.0, 1500.0, 1500.0] for _ in range(n_mw)]
    sess_mw = {"t": t_mw, "setpoint_dps": sp_mw, "rc": rc_mw,
               "throttle_us": [1500.0] * n_mw, "has_setpoint": True, "armed": [1] * n_mw}
    cfg_mw = cfgmod.default_config({"evaluator": {"scenario_max_s": 0.8,
                                                  "scenario_windows": 2}})
    wins_mw = pipeline._pick_scenario_windows(sess_mw, cfg_mw)
    check(len(wins_mw) == 2, f"multi-window count {len(wins_mw)}")
    if len(wins_mw) == 2:
        a0, a1 = wins_mw[0]["window_start_s"], wins_mw[0]["window_end_s"]
        b0, b1 = wins_mw[1]["window_start_s"], wins_mw[1]["window_end_s"]
        check(a1 <= b0 + 1e-9 or b1 <= a0 + 1e-9, "multi-window overlap")
        win0, win1 = (a0, a1), (b0, b1)
        check((win0[0] <= 0.6 <= win0[1] or win0[0] <= 3.6 <= win0[1])
              and (win1[0] <= 0.6 <= win1[1] or win1[0] <= 3.6 <= win1[1])
              and (win0[1] <= win1[0] + 1e-9 or win1[1] <= win0[0] + 1e-9),
              f"multi-window did not cover active regions: {win0} {win1}")

    # multi-window evaluation aggregates windows and is deterministic
    plant_t = plantmod.derive_plant(d2, cfg=cfg_fast)
    scen_list = [evmod.synthetic_protocol(0.8, 1000.0),
                 evmod.synthetic_protocol(0.8, 1000.0)]
    ev_multi = evmod.evaluate_profile_multi(profile_good, d2, plant_t, scen_list, cfg_fast)
    ev_single = evmod.evaluate_profile(profile_good, d2, plant_t, scen_list[0], cfg_fast)
    check(ev_multi.get("available") and len(ev_multi.get("windows", [])) == 2,
          f"multi eval unavailable/windows {ev_multi.get('windows')}")
    check(ev_single.get("available"), "single eval unavailable")
    check(ev_multi["summary"].get("tracking_rms_dps") is not None,
          "multi eval summary missing tracking")

    # calibration uses train-provided logs only and applies current proxy
    fake_tr = {
        "id": "fake_train",
        "t": [i * 0.001 for i in range(100)],
        "motors": [[0.5, 0.5, 0.5, 0.5] for _ in range(100)],
        "ibat_a": [25.0] * 100,
        "armed": [1] * 100,
        "has_ibat": True,
        "has_pid_terms": False,
        "setpoint_dps": [[0.0, 0.0, 0.0] for _ in range(100)],
        "gyro_dps": [[0.0, 0.0, 0.0] for _ in range(100)],
    }
    cfg_cal = cfgmod.default_config()
    cal_res = pipeline._calibrate_evaluator([fake_tr], profile_good, plant_t, cfg_cal)
    check(cal_res.get("method") == "train_logs_v2.4", f"calibration method {cal_res}")
    check("current_i_full_a" in cal_res.get("applied", {}),
          f"current calibration not applied {cal_res}")
    check(abs(cfg_cal["evaluator"].get("current_i_full_a", 0.0) - 100.0) < 1e-6,
          f"current calibration value {cfg_cal['evaluator'].get('current_i_full_a')}")
    check("_d_slopes_raw" not in fake_tr and "t" in fake_tr,
          "calibration mutated train session")

    # iterm_relax reduces I-term accumulation during setpoint steps
    prof_on = copy.deepcopy(profile_good)
    prof_on["iterm_relax"] = "RP"
    prof_on["iterm_relax_type"] = "SETPOINT"
    prof_on["iterm_relax_cutoff_hz"] = 20.0
    prof_off = copy.deepcopy(prof_on)
    prof_off["iterm_relax"] = ""
    scen_r = evmod.synthetic_protocol(1.2, 1000.0)
    cfg_r = cfgmod.default_config()
    tr_on = evmod.simulate_trace(prof_on, d2, plant_t, scen_r, cfg_r)
    tr_off = evmod.simulate_trace(prof_off, d2, plant_t, scen_r, cfg_r)
    sum_i_on = sum(abs(row[a]) for row in tr_on["pid_i"] for a in range(2))
    sum_i_off = sum(abs(row[a]) for row in tr_off["pid_i"] for a in range(2))
    check(sum_i_on < sum_i_off * 0.95,
          f"iterm_relax did not reduce I accumulation: {sum_i_on} vs {sum_i_off}")

    # T-007: train-only I-term scale calibration and zero-baseline J floor
    n_i = 2100
    sp_i = []
    pi_i = []
    ival = 0.0
    for k in range(n_i):
        err_i = 1.0 + 0.0002 * k
        sp_i.append([err_i, 0.0, 0.0])
        pi_i.append([ival, 0.0, 0.0])
        ival += 60.0 * 0.05 * err_i * 0.001
    fake_i = {
        "id": "fake_i_train",
        "t": [k * 0.001 for k in range(n_i)],
        "setpoint_dps": sp_i,
        "gyro_dps": [[0.0, 0.0, 0.0] for _ in range(n_i)],
        "pid_i": pi_i,
        "pid_p": [[0.0, 0.0, 0.0] for _ in range(n_i)],
        "pid_d": [[0.0, 0.0, 0.0] for _ in range(n_i)],
        "pid_f": [[0.0, 0.0, 0.0] for _ in range(n_i)],
        "armed": [1] * n_i,
        "has_pid_terms": True,
        "has_ibat": False,
    }
    prof_i = copy.deepcopy(profile_good)
    prof_i["pid_i"] = [60.0, 60.0, 60.0]
    cfg_cal_i = cfgmod.default_config()
    cal_i = pipeline._calibrate_evaluator([fake_i], prof_i, plant_t, cfg_cal_i)
    got_i = cal_i.get("applied", {}).get("iterm_scale")
    check(got_i is not None and abs(got_i - 0.05) < 0.002,
          f"iterm_scale calibration {got_i} ({cal_i.get('sources', {}).get('iterm_scale')})")
    j_i = pipeline._j_terms({"iterm_near_frac": 0.001}, {"iterm_near_frac": 0.0},
                            {"i_limit_burst_a": 100.0}, cfgmod.default_config())
    j_p = pipeline._j_terms({"pidsum_near_frac": 0.001}, {"pidsum_near_frac": 0.0},
                            {"i_limit_burst_a": 100.0}, cfgmod.default_config())
    check(abs(j_i["terms"]["iterm_near_frac"] - 0.2) < 1e-6,
          f"zero-baseline iterm J norm {j_i['terms']['iterm_near_frac']}")
    check(abs(j_p["terms"]["pidsum_near_frac"] - 1.0) < 1e-6,
          f"zero-baseline pidsum J norm {j_p['terms']['pidsum_near_frac']}")
    check(cfgmod.default_config()["constraints"]["iterm_near_limit_max_frac"] == 0.005
          and cfgmod.default_config()["constraints"]["pid_sum_near_limit_max_frac"] == 0.001
          and cfgmod.default_config()["pass"]["delta_improve"] == 0.02
          and cfgmod.default_config()["pass"]["holdout_j_factor"] == 1.0,
          "thresholds changed")

    # ------------------------------------------------------------------
    # 8. T-008: SITL evaluator conversion / validation / BBL / mocked run
    # ------------------------------------------------------------------
    from pid_tuning import sitl_eval
    base_ctrl = json.loads((repo / "presets" / "control" / "drone_5_racing.json").read_text(encoding="utf-8"))
    flat_3 = {
        "pid_p": [45.4, 55.2, 62.9], "pid_i": [60.0, 64.0, 12.6],
        "pid_d": [54.4, 59.5, 69.0], "pid_ff": [82.0, 86.0, 108.0],
        "d_min": [54.0, 60.9, 0.0],
        "tpa_rate_pct": 28.4, "anti_gravity_gain": 36.0,
        "gyro_lpf1_max_hz": 500.0, "dterm_lpf1_max_hz": 149.6,
        "ff_smooth_pct": 42.0, "motor_idle": 0.07, "motor_range": 0.93,
    }
    c3 = sitl_eval.profile_to_control(flat_3, "drone_3_cinewhoop",
                                      json.loads((repo / "presets" / "control" /
                                                  "drone_3_cinewhoop.json").read_text(encoding="utf-8")))
    sitl_eval.validate_control(c3)
    check(c3["pid"]["p"] == [45, 55, 63] and c3["pid"]["d"] == [54, 60, 69],
          f"flat PID integer conversion {c3['pid']}")
    check(c3["pid"]["d_min"] == [54, 60, 0],
          f"d_min>D rounding not clamped: {c3['pid']['d_min']} vs {c3['pid']['d']}")
    check(c3["pid_advanced"]["tpa_rate_pct"] == 28 and c3["filters"]["dterm_lpf_max_hz"] == 150,
          "flat scalar/filter mapping")
    check(c3["format_version"] == 1 and c3["drone_id"] == "drone_3_cinewhoop",
          "control v1 header")
    bad_ctrl = copy.deepcopy(c3)
    bad_ctrl["pid"]["d_min"][0] = bad_ctrl["pid"]["d"][0] + 1
    try:
        sitl_eval.validate_control(bad_ctrl)
        bad_rejected = False
    except ValueError:
        bad_rejected = True
    check(bad_rejected, "validate_control accepted d_min > D")

    c5 = sitl_eval.profile_to_control(base_ctrl, "drone_5_racing", base_ctrl)
    sitl_eval.validate_control(c5)
    check(c5["pid"] == base_ctrl["pid"] and
          c5["pid_advanced"]["pid_sum_limit"] == base_ctrl["pid_advanced"]["pid_sum_limit"] and
          c5["filters"]["dterm_lpf_max_hz"] == base_ctrl["filters"]["dterm_lpf_max_hz"],
          "control-format roundtrip lost nested fields")
    exp_bbl = sitl_eval.expected_bbl_profile(c5)
    ok_bbl, mm_bbl = sitl_eval.bbl_profile_matches({"bbl_profile": dict(exp_bbl, _source="bbl_header")}, c5)
    check(ok_bbl and not mm_bbl, f"BBL match false negative: {mm_bbl}")
    bad_bbl = dict(exp_bbl)
    bad_bbl["pid_p"] = list(bad_bbl["pid_p"])
    bad_bbl["pid_p"][0] += 1
    ok_bad, mm_bad = sitl_eval.bbl_profile_matches({"bbl_profile": bad_bbl}, c5)
    check(not ok_bad and any("pid_p" in x for x in mm_bad), "BBL mismatch not detected")

    sitl_seen = []

    def fake_runner(ctrl, drone_id, scenario, frames, throttle_us, build_dir, log_root,
                    data_work_dir, descriptor, cfg):
        sitl_seen.append((drone_id, scenario, frames, throttle_us))
        is_cand = ctrl["pid"]["p"][0] != base_ctrl["pid"]["p"][0]
        summary = {
            "available": True, "step_os_pct": 10.0, "rebound_ratio_pct": 5.0,
            "settle_ms": 100.0, "tracking_rms_dps": 18.0 if is_cand else 20.0,
            "noise_hf_rms_dps": 0.1, "top_sat_high_frac": 0.5, "iterm_near_frac": 0.0,
            "pidsum_near_frac": 0.0, "pidsum_near_settle_frac": 0.0,
            "current_peak_a": 50.0, "sag_p99_v": 1.0, "overflow_rows": 0,
            "overflow_rate": 0.0, "bottom_sat_frac": 0.0, "tracking_corr_min": 0.9,
            "max_peak_ratio": 1.0, "has_peak": False,
        }
        return {"available": True, "bbl_matched": True, "mismatches": [],
                "summary": summary, "rc": 0, "applied_bf_pid": "bf_pid=fake"}
    cand_flat = copy.deepcopy(flat_3)
    cand_flat["pid_p"][0] = 50.0
    ev = sitl_eval.evaluate_candidate(cand_flat, "drone_5_racing", base_ctrl,
                                      [{"name": "autotest-axes", "frames": 1900}],
                                      cfg_fast, build_dir=Path("fake_build"),
                                      work_dir=work, descriptor=d2, throttle_us=1242,
                                      runner=fake_runner)
    sc = ev["scenarios"]["autotest-axes"]
    check(ev["all_bbl_matched"] and ev["all_acceptable"] and sc["j_improvement_pct"] > 0,
          f"mocked SITL evaluate_candidate: {sc}")
    check(len(sitl_seen) == 2 and sitl_seen[0][1] == "autotest-axes", "fake runner calls")
    check(sitl_seen[0][3] == 1242 and sitl_seen[1][2] == 1900, "scenario framing")
    check(cfgmod.default_config()["constraints"]["iterm_near_limit_max_frac"] == 0.005
          and cfgmod.default_config()["pass"]["delta_improve"] == 0.02,
          "SITL evaluator threshold drift")
    check(sitl_eval.SITL_EVAL_VERSION == "pid_sitl_eval_v1.0", "SITL evaluator version")

    print(f"PID_TUNING_TEST checks={checks} fails={fails}")
    return 0 if fails == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
