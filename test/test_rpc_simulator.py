import asyncio
import json
from pathlib import Path
import selectors
import signal
import socket
import subprocess
import sys
from time import monotonic
import unittest

from amqtt.broker import Broker
import paho.mqtt.client as mqtt

SIMULATOR = Path(__file__).resolve().parents[1] / "tools/medsafe_rpc_simulator.py"
TOPIC = "v1/devices/me/rpc"
TELEMETRY = "v1/devices/me/telemetry"


class RpcIntegrationTest(unittest.TestCase):
    @classmethod
    def start(cls, command, stop_signal=signal.SIGTERM):
        process = subprocess.Popen(
            command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT
        )
        cls.addClassCleanup(process.stdout.close)
        cls.addClassCleanup(cls.stop, process, stop_signal)
        return process

    @staticmethod
    def stop(process, stop_signal):
        if process.poll() is None:
            process.send_signal(stop_signal)
            try:
                process.wait(timeout=3)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()

    @classmethod
    def wait_for(cls, process, marker):
        with selectors.DefaultSelector() as selector:
            selector.register(process.stdout, selectors.EVENT_READ)
            output = bytearray()
            while marker not in output:
                if not selector.select(timeout=5):
                    raise RuntimeError(f"Tiempo de espera agotado: {output!r}")
                chunk = process.stdout.read1(4096)
                if not chunk:
                    raise RuntimeError(f"Proceso finalizado: {output!r}")
                output.extend(chunk)

    @classmethod
    def setUpClass(cls):
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            cls.port = str(sock.getsockname()[1])
        broker = cls.start([sys.executable, __file__, "--broker", cls.port])
        cls.wait_for(broker, b"Broker listo")
        simulator = cls.start(
            [sys.executable, str(SIMULATOR), "--local", "--port",
             cls.port, "--emulate-hardware", "--trace-telemetry",
             "--temperature", "35", "--light-inside", "80"],
            stop_signal=signal.SIGINT,
        )
        cls.wait_for(simulator, b"Telemetr\xc3\xada MQTT confirmada:")

    def assert_rpc(self, request_id, payload, status, reason=None,
                   lid_state=None, confirmed_state=None, automatic_close=False,
                   temperature_alarm=None):
        topic = f"{TOPIC}/response/{request_id}"
        responses = []
        states = []
        confirmed = False
        alarm_reported = False
        client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)

        def on_connect(client, _data, _flags, result, _properties):
            self.assertFalse(result.is_failure)
            subscriptions = [(topic, 1)]
            if confirmed_state or temperature_alarm is not None:
                subscriptions.append((TELEMETRY, 1))
            client.subscribe(subscriptions)

        def on_subscribe(client, _data, _mid, results, _properties):
            self.assertTrue(results)
            self.assertTrue(all(not result.is_failure for result in results))
            client.publish(f"{TOPIC}/request/{request_id}", payload, qos=1)

        def on_message(_client, _data, message):
            nonlocal alarm_reported, confirmed
            data = json.loads(message.payload)
            self.assertFalse(message.retain)
            self.assertIs(data["simulated"], True)
            if message.topic == TELEMETRY:
                self.assertEqual(data["temperature"], data["temperatureC"])
                self.assertEqual(data["light_inside"], data["lightInsidePct"])
                self.assertEqual(data["light_outside"], data["lightOutsidePct"])
                self.assertEqual(data["lid_state"], data["lidState"])
                if not states or data["lidState"] != states[-1]:
                    states.append(data["lidState"])
                if temperature_alarm is not None:
                    self.assertEqual(data["temperatureC"], 35)
                    if data["temperatureAlarm"] is temperature_alarm:
                        alarm_reported = True
                if automatic_close:
                    self.assertEqual(data["temperatureC"], 35)
                    self.assertIs(data["temperatureAlarm"], True)
                    if data["lidState"] == "WARNING":
                        self.assertIs(data["warningActive"], True)
                if data["lidState"] == confirmed_state and lid_state in states:
                    self.assertIs(data["lidConfirmed"], True)
                    switch = "openSwitch" if confirmed_state == "OPEN" else "closedSwitch"
                    self.assertIs(data[switch], True)
                    confirmed = True
            else:
                self.assertEqual(message.topic, topic)
                responses.append(data)

        client.on_connect = on_connect
        client.on_subscribe = on_subscribe
        client.on_message = on_message
        client.connect("127.0.0.1", int(self.port))
        try:
            deadline = monotonic() + (12 if automatic_close else 5)
            while monotonic() < deadline:
                self.assertEqual(client.loop(timeout=0.1), mqtt.MQTT_ERR_SUCCESS)
                if (responses and (not confirmed_state or confirmed)
                        and (temperature_alarm is None or alarm_reported)):
                    break
        finally:
            client.disconnect()
        expected = {"status": status, "simulated": True}
        if reason:
            expected["reason"] = reason
        if lid_state:
            expected["lidState"] = lid_state
        self.assertEqual(responses, [expected])
        if confirmed_state:
            self.assertTrue(confirmed, states)
        if temperature_alarm is not None:
            self.assertTrue(alarm_reported, f"Falta temperatureAlarm={temperature_alarm}")
        if automatic_close:
            self.assertEqual(states[states.index("OPENING"):],
                             ["OPENING", "OPEN", "WARNING", "CLOSING", "CLOSED"])

    def test_automatic_close_and_temperature_alarm(self):
        self.assert_rpc("90", '{"method":"openLid"}', "accepted",
                        lid_state="OPENING", confirmed_state="CLOSED", automatic_close=True)

    def test_lid_round_trip(self):
        self.assert_rpc("0", '{"method":"closeLid"}', "rejected", "invalid_state",
                        lid_state="CLOSED")
        self.assert_rpc("001", '{"method":"openLid","params":null}', "accepted",
                        lid_state="OPENING", confirmed_state="OPEN")
        self.assert_rpc("2", '{"method":"closeLid","params":{}}', "accepted",
                        lid_state="CLOSING", confirmed_state="CLOSED")

    def test_unknown_method(self):
        self.assert_rpc("3", '{"method":"toggleLid"}', "rejected", "unknown_method")

    def test_malformed_json(self):
        self.assert_rpc("4", '{"method":', "rejected", "invalid_request")

    def test_temperature_alarm_changes_over_mqtt(self):
        self.assert_rpc("51", '{"method":"setTemperatureThreshold","params":40}', "accepted",
                        temperature_alarm=False)
        self.assert_rpc("52", '{"method":"setTemperatureThreshold","params":30}', "accepted",
                        temperature_alarm=True)

    def test_thresholds(self):
        self.assert_rpc("5", '{"method":"setLightThreshold","params":70}', "accepted")
        self.assert_rpc("6", '{"method":"setTemperatureThreshold","params":25}', "accepted")
        self.assert_rpc("7", '{"method":"setLightThreshold","params":55}', "rejected", "invalid_params")
        self.assert_rpc(
            "8", '{"method":"setTemperatureThreshold","params":true}', "rejected", "invalid_params"
        )


async def run_broker(port):
    broker = Broker({
        "listeners": {"default": {"type": "tcp", "bind": f"127.0.0.1:{port}"}},
        "plugins": {"amqtt.plugins.authentication.AnonymousAuthPlugin": {"allow_anonymous": True}},
    })
    await broker.start()
    print("Broker listo", flush=True)
    await asyncio.Event().wait()


if __name__ == "__main__":
    if sys.argv[1:2] == ["--broker"]:
        asyncio.run(run_broker(sys.argv[2]))
    else:
        unittest.main()
