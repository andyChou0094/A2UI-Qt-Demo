"""Bounded, process-local simulated environment."""
import asyncio
import random
import uuid
from datetime import datetime, timezone
from threading import RLock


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
        self.active = set()
        self.next_alarm = 1
        self.advance()

    def advance(self):
        with self.lock:
            self.observed_at = self.clock().strftime("%Y-%m-%dT%H:%M:%SZ")
            for point in self.points:
                temperature = round(self.random.uniform(17, 37), 1)
                humidity = round(self.random.uniform(35, 85), 1)
                sample = {"temperature": temperature, "humidity": humidity,
                          "observedAt": self.observed_at}
                point.update(sample)
                point["trend"].append(sample)
                del point["trend"][:-60]
                key = point["id"]
                if temperature >= 30:
                    if key not in self.active:
                        self._new_alarm(point)
                    self.active.add(key)
                else:
                    self.active.discard(key)
            self.revision += 1

    def _new_alarm(self, point):
        if len(self.alarms) == 50:
            confirmed = next((i for i in range(len(self.alarms) - 1, -1, -1)
                              if self.alarms[i]["acknowledged"]), None)
            if confirmed is None:
                return
            del self.alarms[confirmed]
        self.alarms.insert(0, {"id": str(self.next_alarm), "pointId": point["id"],
                               "temperature": point["temperature"],
                               "observedAt": self.observed_at, "acknowledged": False})
        self.next_alarm += 1

    def snapshot(self):
        from copy import deepcopy
        with self.lock:
            return deepcopy({"instanceId": self.instance_id, "revision": self.revision, "observedAt": self.observed_at,
                             "points": self.points, "alarms": self.alarms})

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
