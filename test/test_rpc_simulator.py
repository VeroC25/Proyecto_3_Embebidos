import asyncio
import json
from pathlib import Path
import selectors
import socket
import subprocess
import sys
import unittest

from amqtt.broker import Broker
import paho.mqtt.client as mqtt

SIMULATOR = Path(__file__).resolve().parents[1] / "tools/medsafe_rpc_simulator.py"
TOPIC = "v1/devices/me/rpc"


class RpcIntegrationTest(unittest.TestCase):
    @classmethod
    def start(cls, command):
        process = subprocess.Popen(
            command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT
        )
        cls.addClassCleanup(process.stdout.close)
        cls.addClassCleanup(cls.stop, process)
        return process

    @staticmethod
    def stop(process):
        if process.poll() is None:
            process.terminate()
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
        simulator = cls.start([sys.executable, str(SIMULATOR), "--local", "--port", cls.port])
        cls.wait_for(simulator, b"Listo para recibir RPC")

    def assert_rpc(self, request_id, payload, status, reason=None):
        topic = f"{TOPIC}/response/{request_id}"
        responses = []
        client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)

        def on_connect(client, _data, _flags, result, _properties):
            self.assertFalse(result.is_failure)
            client.subscribe(topic, qos=1)

        def on_subscribe(client, _data, _mid, results, _properties):
            self.assertEqual(len(results), 1)
            self.assertFalse(results[0].is_failure)
            client.publish(f"{TOPIC}/request/{request_id}", payload, qos=1)

        def on_message(_client, _data, message):
            self.assertEqual(message.topic, topic)
            self.assertFalse(message.retain)
            responses.append(json.loads(message.payload))

        client.on_connect = on_connect
        client.on_subscribe = on_subscribe
        client.on_message = on_message
        client.connect("127.0.0.1", int(self.port))
        try:
            for _ in range(50):
                self.assertEqual(client.loop(timeout=0.1), mqtt.MQTT_ERR_SUCCESS)
                if responses:
                    break
        finally:
            client.disconnect()
        expected = {"status": status, "simulated": True}
        if reason:
            expected["reason"] = reason
        self.assertEqual(responses, [expected])

    def test_open_lid(self):
        self.assert_rpc("001", '{"method":"openLid","params":null}', "accepted")

    def test_close_lid(self):
        self.assert_rpc("2", '{"method":"closeLid","params":{}}', "accepted")

    def test_unknown_method(self):
        self.assert_rpc("3", '{"method":"toggleLid"}', "rejected", "unknown_method")

    def test_malformed_json(self):
        self.assert_rpc("4", '{"method":', "rejected", "invalid_request")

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
