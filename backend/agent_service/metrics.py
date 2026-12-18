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

    def fail(self, stage):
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
        }
