"""Simulador RPC de MedSafe para ThingsBoard Cloud."""

from contextlib import nullcontext
import argparse
import getpass
import json
import math
import os
import re
import ssl
import subprocess
import sys
from time import monotonic
import warnings

import paho.mqtt.client as mqtt

from medsafe_hardware_emulator import (
    add_hardware_options,
    emulate_hardware,
    validate_hardware_options,
)

REQUEST = "v1/devices/me/rpc/request/"
RESPONSE = "v1/devices/me/rpc/response/"
TELEMETRY = "v1/devices/me/telemetry"
DASHBOARD_KEYS = {
    "temperature": "temperatureC",
    "light_inside": "lightInsidePct",
    "light_outside": "lightOutsidePct",
    "lid_state": "lidState",
}
LID_ACTIONS = {"openLid": "open", "closeLid": "close"}
THRESHOLD_ACTIONS = {"setLightThreshold": "light", "setTemperatureThreshold": "temperature"}


def response_for(payload, hardware=None):
    response = {"status": "rejected", "simulated": True}
    try:
        request = json.loads(payload)
    except (ValueError, RecursionError):
        return dict(response, reason="invalid_request")
    method = request.get("method") if isinstance(request, dict) else None
    if not isinstance(method, str) or not method:
        return dict(response, reason="invalid_request")
    if method in LID_ACTIONS:
        if hardware is None:
            return dict(response, status="accepted")
        accepted = hardware.step(LID_ACTIONS[method])
        response["lidState"] = hardware.snapshot["lidState"]
        if accepted:
            return dict(response, status="accepted")
        return dict(response, reason="invalid_state")
    if method in THRESHOLD_ACTIONS:
        # Límites de la configuración base del firmware.
        value = request.get("params")
        valid = type(value) in (int, float) and (
            type(value) is int or math.isfinite(value)
        )
        lower, upper = (55, 100) if method == "setLightThreshold" else (-40, 125)
        if valid and lower <= value <= upper and (
            method != "setLightThreshold" or value > lower
        ):
            if hardware is None or hardware.step(THRESHOLD_ACTIONS[method], value):
                return dict(response, status="accepted")
        return dict(response, reason="invalid_params")
    return dict(response, reason="unknown_method")


def run(args, token, hardware):
    view = None
    if args.gui:
        try:
            from medsafe_hardware_view import Gtk, HardwareView
        except ImportError as error:
            raise RuntimeError("La vista requiere PyGObject, GTK 4 y Pycairo") from error
        if not Gtk.init_check():
            raise RuntimeError("No se pudo abrir una sesión gráfica GTK")
        view = HardwareView(hardware)

    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
    if token:
        client.username_pw_set(token)
    if not args.local:
        client.tls_set_context(ssl.create_default_context(cafile=args.ca_file))

    def check(code):
        if code != mqtt.MQTT_ERR_SUCCESS:
            raise RuntimeError(mqtt.error_string(code))

    ready = False
    last_snapshot = None
    last_publish = 0.0
    pending_telemetry = None

    def publish_telemetry():
        nonlocal last_snapshot, last_publish, pending_telemetry
        if hardware is None or not ready:
            return
        now = monotonic()
        if pending_telemetry is not None:
            if now - last_publish >= 5:
                raise RuntimeError("El broker no confirmó la telemetría MQTT en 5 s")
            return

        # Intermediate servo frames are local. Coalesce sensor edits during a drag.
        snapshot = {key: value for key, value in hardware.snapshot.items()
                    if key != "lidPositionPct"}
        if snapshot == last_snapshot:
            return
        if (last_snapshot is not None and now - last_publish < 1
                and snapshot["lidState"] == last_snapshot["lidState"]):
            return

        payload = dict(snapshot, **{
            legacy: snapshot[current] for legacy, current in DASHBOARD_KEYS.items()
        })
        published = client.publish(TELEMETRY, json.dumps(payload), qos=1)
        check(published.rc)
        last_snapshot = snapshot
        last_publish = now
        pending_telemetry = (published.mid, payload)

    def on_publish(_client, _data, mid, reason, _properties):
        nonlocal pending_telemetry
        if pending_telemetry is None or mid != pending_telemetry[0]:
            return
        if reason.is_failure:
            raise RuntimeError(f"El broker rechazó la telemetría MQTT: {reason}")
        _, payload = pending_telemetry
        pending_telemetry = None
        if args.trace_telemetry:
            print(f"Telemetría MQTT confirmada: {json.dumps(payload)}", flush=True)

    def on_connect(client, _data, _flags, reason, _properties):
        if reason.is_failure:
            raise RuntimeError(f"MQTT rechazó la conexión: {reason}")
        code, _ = client.subscribe(REQUEST + "+", qos=1)
        check(code)

    def on_subscribe(_client, _data, _mid, reasons, _properties):
        nonlocal ready
        if len(reasons) != 1 or reasons[0].is_failure:
            raise RuntimeError("El broker rechazó la suscripción RPC")
        ready = True
        print("Listo para recibir RPC simuladas.", flush=True)

    def on_message(client, _data, message):
        topic = message.topic
        request_id = topic.removeprefix(REQUEST)
        if message.retain or not topic.startswith(REQUEST) or not re.fullmatch(
            r"-?[0-9]+", request_id
        ):
            return
        payload = json.dumps(response_for(message.payload, hardware))
        check(client.publish(RESPONSE + request_id, payload, qos=1).rc)
        print(f"RPC {request_id}: {payload}", flush=True)
        publish_telemetry()

    client.on_connect = on_connect
    client.on_subscribe = on_subscribe
    client.on_message = on_message
    client.on_publish = on_publish
    check(client.connect(args.host, args.port, keepalive=30))
    try:
        while True:
            check(client.loop(timeout=0.04 if view else (0.1 if hardware else 0.25)))
            if view:
                view.poll()
                if view.closed:
                    break
            if hardware:
                hardware.step()
                publish_telemetry()
    finally:
        client.disconnect()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", help="Broker MQTT de ThingsBoard")
    parser.add_argument("--port", type=int)
    parser.add_argument("--ca-file", help="Certificado CA indicado por ThingsBoard")
    parser.add_argument("--local", action="store_true", help="Broker local sin credenciales")
    parser.add_argument("--emulate-hardware", action="store_true",
                        help="Ejecuta la lógica C++ y publica telemetría simulada")
    parser.add_argument("--gui", action="store_true",
                        help="Muestra el hardware virtual mientras llegan RPC")
    parser.add_argument("--trace-telemetry", action="store_true",
                        help="Muestra los valores de telemetría confirmados por MQTT")
    add_hardware_options(parser)
    args = parser.parse_args()
    validate_hardware_options(parser, args)
    if args.gui:
        args.emulate_hardware = True
    if args.local:
        if args.host not in (None, "127.0.0.1") or args.ca_file:
            parser.error("--local solo admite 127.0.0.1 sin TLS")
        args.host = "127.0.0.1"
    else:
        args.host = args.host or "mqtt.thingsboard.cloud"
    if args.port is None:
        args.port = 1883 if args.local else 8883
    if not 1 <= args.port <= 65535:
        parser.error("Puerto fuera de rango")

    try:
        token = None
        if not args.local:
            token = os.environ.get("THINGSBOARD_TOKEN")
            if not token:
                with warnings.catch_warnings():
                    warnings.simplefilter("error", getpass.GetPassWarning)
                    token = getpass.getpass("Token de MedSafe_ESP32: ").strip()
            if not token:
                raise RuntimeError("El token está vacío")
        context = emulate_hardware(args) if args.emulate_hardware else nullcontext()
        with context as hardware:
            run(args, token, hardware)
    except KeyboardInterrupt:
        return 0
    except (RuntimeError, OSError, EOFError, subprocess.CalledProcessError,
            getpass.GetPassWarning) as error:
        print(f"Error de simulación MQTT: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
