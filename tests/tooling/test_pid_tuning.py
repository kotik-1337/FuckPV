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

    print(f"PID_TUNING_TEST checks={checks} fails={fails}")
    return 0 if fails == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
