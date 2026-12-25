"""Bounded, process-local simulated environment."""
import asyncio
import random
import uuid
from datetime import datetime, timezone
from threading import RLock


THRESHOLDS = {"temperature": {"low": 18, "high": 30}, "humidity": {"low": 40, "high": 75}}
METRICS = ("temperature", "humidity")
DIRECTIONS = ("low", "high")


def utc_now():
    return datetime.now(timezone.utc)


class MonitoringService:
    def __init__(self, seed=None, clock=utc_now, instance_id=None):
        self.instance_id = instance_id or uuid.uuid4().hex
        self.random = random.Random(seed)
        self.clock = clock
        self.lock = RLock()
        self.revision = 0
        self.observed_at = ""
        self.points = [{"id": key, "name": name, "temperature": 0, "humidity": 0,
                        "observedAt": "", "trend": []}
                       for key, name in (("a", "A 区"), ("b", "B 区"), ("c", "C 区"))]
        self.alarms = []
        self.active = {}
        self.targets = {}
        self.next_alarm = 1
        self.advance()

    def _reading(self, point, metric):
        low = THRESHOLDS[metric]["low"]
        high = THRESHOLDS[metric]["high"]
        minimum, maximum, step = (17, 37, 1.6) if metric == "temperature" else (35, 85, 4)
        if not point["trend"]:
            return round(self.random.uniform(low + step, high - step), 1)

        key = point["id"], metric
        previous = point[metric]
        if key not in self.targets and low < previous < high and self.random.random() < 0.06:
            self.targets[key] = self.random.choice((minimum, maximum))
        target = self.targets.get(key, (low + high) / 2)
        drift = (target - previous) * (0.55 if key in self.targets else 0.16)
        delta = drift + self.random.uniform(-0.6, 0.6) * step
        value = round(max(minimum, min(maximum, previous + max(-step, min(step, delta)))), 1)
        if value <= low or value >= high:
            self.targets.pop(key, None)
        return value

    def advance(self):
        with self.lock:
            self.observed_at = self.clock().strftime("%Y-%m-%dT%H:%M:%SZ")
            for point in self.points:
                sample = {metric: self._reading(point, metric) for metric in METRICS}
                sample["observedAt"] = self.observed_at
                point.update(sample)
                point["trend"].append(sample)
                del point["trend"][:-60]
                self._check_alarms(point["id"], sample)
            self.revision += 1

    def _check_alarms(self, point_id, sample):
        for metric in METRICS:
            limits = THRESHOLDS[metric]
            for direction in DIRECTIONS:
                threshold = limits[direction]
                key = point_id, metric, direction
                outside = sample[metric] >= threshold if direction == "high" else sample[metric] <= threshold
                if not outside:
                    active = self.active.pop(key, None)
                    if active is not None:
                        active["recoveredAt"] = sample["observedAt"]
                elif key not in self.active:
                    alarm = dict(sample, id=str(self.next_alarm), pointId=point_id, metric=metric,
                                 direction=direction, threshold=threshold, acknowledged=False, recoveredAt=None)
                    self.next_alarm += 1
                    # Active episodes survive eviction until the first normal sample.
                    self.active[key] = alarm
                    if len(self.alarms) == 50:
                        oldest = next((row for row in reversed(self.alarms) if row["acknowledged"]),
                                      self.alarms[-1])
                        self.alarms.remove(oldest)
                    self.alarms.insert(0, alarm)

    def snapshot(self):
        from copy import deepcopy
        with self.lock:
            return deepcopy({"instanceId": self.instance_id, "revision": self.revision, "observedAt": self.observed_at,
                             "thresholds": THRESHOLDS, "points": self.points, "alarms": self.alarms})

    def acknowledge(self, alarm_id):
        with self.lock:
            for alarm in self.alarms:
                if alarm["id"] == alarm_id:
                    if not alarm["acknowledged"]:
                        alarm["acknowledged"] = True
                        self.revision += 1
                    return self.snapshot()
            raise KeyError(alarm_id)

    async def run(self):
        while True:
            await asyncio.sleep(self.random.uniform(1, 4))
            self.advance()
