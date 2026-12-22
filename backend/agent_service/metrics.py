"""Call counts and elapsed times for one composition request."""

from contextlib import contextmanager
import time


class CompositionMetrics(object):
    def __init__(self):
        self.llm_calls = 0
        self.layout_plan_parser_calls = 0
        self.compiler_calls = 0
        self.renderer_calls = 0
        self.llm_seconds = 0.0
        self.layout_plan_parser_seconds = 0.0
        self.compiler_seconds = 0.0
        self.renderer_seconds = 0.0
        self.first_failure_stage = None
        self.first_failure_code = None
        self.last_failure_stage = None
        self.fallback_failure_stage = None
        self.intent_kind = None
        self.model_plan_valid = False
        self.fallback_attempted = False
        self.fallback_succeeded = False
        self.fallback_skip_reason = None
        self.fallback_error_code = None
        self.validator_calls = 0
        self.validator_seconds = 0.0

    def fail(self, stage):
        self.last_failure_stage = stage
        if self.first_failure_stage is None:
            self.first_failure_stage = stage

    @contextmanager
    def measure(self, stage):
        name = stage.replace("-", "_")
        calls = name + "_calls"
        seconds = name + "_seconds"
        setattr(self, calls, getattr(self, calls) + 1)
        started = time.monotonic()
        try:
            yield
        except Exception:
            self.fail(stage)
            raise
        finally:
            setattr(self, seconds, getattr(self, seconds) + time.monotonic() - started)

    def snapshot(self):
        return {
            "calls": {"llm": self.llm_calls, "layoutPlanParser": self.layout_plan_parser_calls,
                      "compiler": self.compiler_calls, "renderer": self.renderer_calls},
            "stageSeconds": {"llm": self.llm_seconds, "layoutPlanParser": self.layout_plan_parser_seconds,
                             "compiler": self.compiler_seconds, "renderer": self.renderer_seconds},
            "firstFailureStage": self.first_failure_stage,
            "firstFailureCode": self.first_failure_code,
            "intentKind": self.intent_kind,
            "modelPlanValid": self.model_plan_valid,
            "fallbackAttempted": self.fallback_attempted,
            "fallbackSucceeded": self.fallback_succeeded,
            "fallbackSkipReason": self.fallback_skip_reason,
            "fallbackErrorCode": self.fallback_error_code,
            "fallbackFailureStage": self.fallback_failure_stage,
            "validatorCalls": self.validator_calls,
            "validatorSeconds": self.validator_seconds,
        }
