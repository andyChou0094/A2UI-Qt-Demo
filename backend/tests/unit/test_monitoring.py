from datetime import datetime, timedelta, timezone
import unittest

from backend.business.monitoring.service import MonitoringService


class MonitoringTest(unittest.TestCase):
    def setUp(self):
        self.now = datetime(2026, 1, 1, tzinfo=timezone.utc)
        self.service = MonitoringService(4, lambda: self.now, "test")

    def sample(self, temperature, humidity, point="a"):
        self.now += timedelta(seconds=1)
        stamp = self.now.strftime("%Y-%m-%dT%H:%M:%SZ")
        self.service._check_alarms(point, dict(temperature=temperature, humidity=humidity, observedAt=stamp))
        return stamp

    def test_continuity_and_query_independence(self):
        other = MonitoringService(4, lambda: self.now, "test")
        for i in range(300):
            self.now += timedelta(seconds=1 + i % 4)
            self.service.advance()
            other.advance()
            if i % 5 == 0:
                self.assertEqual(self.service.snapshot(), self.service.snapshot())
        data = self.service.snapshot()
        self.assertEqual(data, other.snapshot())
        for point in data["points"]:
            trend = point["trend"]
            self.assertEqual(len(trend), 60)
            for a, b in zip(trend, trend[1:]):
                self.assertLessEqual(abs(a["temperature"] - b["temperature"]), 1.601)
                self.assertLessEqual(abs(a["humidity"] - b["humidity"]), 4.001)
        self.assertEqual({row["threshold"] for row in data["alarms"] if row["recoveredAt"]}, {18, 30, 40, 75})

    def test_simultaneous_boundaries_and_independent_recovery(self):
        trigger = self.sample(30, 75)
        self.sample(31, 80)
        self.sample(30, 60, "b")
        rows = self.service.alarms
        self.assertEqual(len(rows), 3)
        self.assertEqual(rows[-1]["observedAt"], trigger)
        self.assertEqual(rows[-1]["temperature"], 30)
        self.service.acknowledge("1")
        self.assertIsNone(rows[-1]["recoveredAt"])
        recovery = self.sample(29.9, 74.9)
        self.assertEqual([row["recoveredAt"] for row in rows], [None, recovery, recovery])
        self.assertFalse(rows[-2]["acknowledged"])
        result = self.service.acknowledge("2")
        self.assertEqual(result, self.service.acknowledge("2"))
        self.assertEqual(result["alarms"][-2]["recoveredAt"], recovery)
        self.sample(18, 40)
        self.assertEqual([row["threshold"] for row in rows[:2]], [40, 18])
        recovered = self.sample(18.1, 40.1)
        self.sample(18, 41)
        self.assertEqual(len(rows), 6)
        self.assertNotEqual(rows[0]["id"], rows[2]["id"])
        self.assertEqual(rows[2]["recoveredAt"], recovered)
        self.assertEqual(rows[-1]["recoveredAt"], recovery)

    def test_history_eviction_does_not_restart_ongoing_event(self):
        self.sample(31, 60)
        for _ in range(49):
            self.sample(18, 50, "b")
            self.sample(19, 50, "b")
        for key in ("20", "3"):
            self.service.acknowledge(key)
        for expected in ("3", "20", "1"):
            self.sample(18, 50, "b")
            self.sample(19, 50, "b")
            with self.assertRaises(KeyError):
                self.service.acknowledge(expected)
        self.sample(32, 60)
        self.assertEqual(len(self.service.alarms), 50)
        self.assertEqual(self.service.alarms[0]["id"], "53")
        self.sample(29, 60)
        self.sample(30, 60)
        self.assertEqual(self.service.alarms[0]["id"], "54")
