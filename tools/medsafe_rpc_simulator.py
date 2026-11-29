"""Simulador RPC de MedSafe para ThingsBoard Cloud."""

import argparse
import getpass
import json
import math
import os
import re
import ssl
import sys
import warnings

import paho.mqtt.client as mqtt

REQUEST = "v1/devices/me/rpc/request/"
RESPONSE = "v1/devices/me/rpc/response/"


def response_for(payload):
    response = {"status": "rejected", "simulated": True}
    try:
        request = json.loads(payload)
    except (ValueError, RecursionError):
        return dict(response, reason="invalid_request")
    method = request.get("method") if isinstance(request, dict) else None
    if not isinstance(method, str) or not method:
        return dict(response, reason="invalid_request")
    if method in ("openLid", "closeLid"):
        return dict(response, status="accepted")
    if method in ("setLightThreshold", "setTemperatureThreshold"):
        # Límites de la configuración base del firmware.
        value = request.get("params")
        valid = type(value) in (int, float) and (
            type(value) is int or math.isfinite(value)
        )
        lower, upper = (55, 100) if method == "setLightThreshold" else (-40, 125)
        if valid and lower <= value <= upper and (
            method != "setLightThreshold" or value > lower
        ):
            return dict(response, status="accepted")
        return dict(response, reason="invalid_params")
    return dict(response, reason="unknown_method")


def run(args, token):
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
    if token:
        client.username_pw_set(token)
    if not args.local:
        client.tls_set_context(ssl.create_default_context(cafile=args.ca_file))

    def check(code):
        if code != mqtt.MQTT_ERR_SUCCESS:
            raise RuntimeError(mqtt.error_string(code))

    def on_connect(client, _data, _flags, reason, _properties):
        if reason.is_failure:
            raise RuntimeError(f"MQTT rechazó la conexión: {reason}")
        code, _ = client.subscribe(REQUEST + "+", qos=1)
        check(code)

    def on_subscribe(_client, _data, _mid, reasons, _properties):
        if len(reasons) != 1 or reasons[0].is_failure:
            raise RuntimeError("El broker rechazó la suscripción RPC")
        print("Listo para recibir RPC simuladas.", flush=True)

    def on_message(client, _data, message):
        topic = message.topic
        request_id = topic.removeprefix(REQUEST)
        if message.retain or not topic.startswith(REQUEST) or not re.fullmatch(
            r"-?[0-9]+", request_id
        ):
            return
        payload = json.dumps(response_for(message.payload))
        check(client.publish(RESPONSE + request_id, payload, qos=1).rc)
        print(f"RPC {request_id}: {payload}", flush=True)

    client.on_connect = on_connect
    client.on_subscribe = on_subscribe
    client.on_message = on_message
    check(client.connect(args.host, args.port, keepalive=30))
    try:
        while True:
            check(client.loop(timeout=0.25))
    finally:
        client.disconnect()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", help="Broker MQTT de ThingsBoard")
    parser.add_argument("--port", type=int)
    parser.add_argument("--ca-file", help="Certificado CA indicado por ThingsBoard")
    parser.add_argument("--local", action="store_true", help="Broker local sin credenciales")
    args = parser.parse_args()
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
        run(args, token)
    except KeyboardInterrupt:
        return 0
    except (RuntimeError, OSError, EOFError, getpass.GetPassWarning) as error:
        print(f"Error de simulación MQTT: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
