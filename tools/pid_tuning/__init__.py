# SPDX-License-Identifier: MIT
"""tools/pid_tuning — universal offline PID tuning pipeline (T-223, algorithm v2 T-251).

The package works for an arbitrary ``drone_descriptor_v1`` and raw Betaflight
4.5.1 logs/telemetry.  It never branches on the descriptor ``class``/``name``
labels: all physical limits, metrics, constraints and search bounds are derived
from the descriptor, the profile and the sessions' own baseline.

Public modules:
  config      — algorithm/detector/plant versions and default config;
  descriptor  — drone_descriptor_v1 validation, completeness L0/L1/L2, preset bridge;
  logio       — BBL (existing project parser) + CSV + meta/manifest session loader;
  metrics     — segmentation, step/release/rebound, PSD/Welch, saturation,
                current/sag, PID-sum/I, anomalies, bootstrap CI;
  plant       — physical profile (TWR, alpha_max, I_limit, sag model, f_nyq);
  evaluator   — deterministic offline response model + pluggable evaluator hook;
  pipeline    — baseline/deficits/constraints/J, coordinate descent search,
                holdout, PASS verdict, canonical JSON + Markdown reports;
  synth       — deterministic synthetic BF 4.5.1 sessions (tests/demo only).
"""

ALGORITHM_VERSION = "pid_algorithm_v2"
DESCRIPTOR_VERSION = 1
DETECTOR_VERSION = "pid_detectors_v2.3"
PLANT_MODEL_VERSION = "pid_plant_v2.3"
EVALUATOR_VERSION = "pid_offline_model_v2.4"
LOGIO_VERSION = "pid_logio_v2.2"
SITL_EVAL_VERSION = "pid_sitl_eval_v1.0"

__all__ = [
    "ALGORITHM_VERSION",
    "DESCRIPTOR_VERSION",
    "DETECTOR_VERSION",
    "PLANT_MODEL_VERSION",
    "EVALUATOR_VERSION",
    "LOGIO_VERSION",
]
