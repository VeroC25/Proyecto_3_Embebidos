# Proyecto_3_Embebidos
MedSafe: Sistema IoT de monitoreo ambiental y cierre automático de una caja para almacenamiento de medicamentos

## Estado

Este repositorio no tenía firmware inicial. Se creó una base PlatformIO para
ESP32 con cinco tareas FreeRTOS, máquina de estados, MQTT/ThingsBoard, RPC,
búfer circular y interfaces de hardware independientes.

## Compilación

```bash
pio run
pio run --target upload
pio device monitor -b 115200
```

## Configuración local

Copiar el ejemplo y completar credenciales solo en el equipo local:

```bash
cp include/secrets.h.example include/secrets.h
```

`include/secrets.h` está ignorado por Git.

## Arquitectura

- `TaskSensors`: adquisición cada 200 ms y publicación estructurada.
- `TaskControl`: propietario exclusivo del servo y máquina de estados.
- `TaskSupervision`: finales de carrera y botón local.
- `TaskNetwork`: Wi-Fi, MQTT, RPC y reconexión asíncrona.
- `TaskLogger`: salida serial acotada de eventos.

Hardware de la compañera:

- Implementar o reemplazar `Esp32Hardware` mediante `HardwareInterface`.
- Mantener adquisición y protección locales independientes de red.
- El servo no recibe confirmación por ángulo: solo los finales físicos pasan a
  `OPEN` o `CLOSED`.
- No alimentar el servo desde el pin de 3.3 V ni probar sin verificar la
  alimentación, tierras comunes y el recorrido sin obstáculos.

## RPC

El dispositivo escucha `v1/devices/me/rpc/request/+` y responde en
`v1/devices/me/rpc/response/<id>` con el mismo identificador recibido.

- `openLid` inicia la apertura desde `CLOSED`.
- `closeLid` inicia el cierre desde `OPEN`.
- `setLightThreshold` y `setTemperatureThreshold` reciben un `params` numérico.

El firmware devuelve `{"status":"accepted"}` cuando la máquina de estados acepta
el comando, o `{"status":"rejected"}` cuando lo rechaza. Los finales de carrera
confirman los estados `OPEN` y `CLOSED`. La tarea de red publica las respuestas
que recibe de la tarea de control mediante una cola FreeRTOS.

### Probar desde el dashboard sin ESP32

En Ubuntu, desde la raíz del repositorio:

```bash
python3 -m venv .venv-rpc
source .venv-rpc/bin/activate
python -m pip install -r tools/requirements-rpc.txt
python tools/medsafe_rpc_simulator.py
```

El simulador pide el token de acceso de `MedSafe_ESP32` en la terminal. Pégalo
en el prompt oculto. También admite la variable de entorno `THINGSBOARD_TOKEN`.
Por defecto se conecta por TLS a `mqtt.thingsboard.cloud:8883`. Si **Check
connectivity** del dispositivo indica otro broker, usa `--host`. La opción
`--ca-file` admite la CA que indique ThingsBoard. Consulta la
[documentación de conexión de ThingsBoard Cloud](https://thingsboard.io/docs/paas/reference/mqtt-api/getting-connected/).

1. Espera a que la terminal muestre `Listo para recibir RPC simuladas.`
2. Con los botones configurados como RPC bidireccional y dirigidos a
   `MedSafe_ESP32`, pulsa primero `openLid` y luego `closeLid`.
3. Comprueba que ambas llamadas concluyan sin timeout. La terminal muestra
   el ID de cada solicitud y la respuesta `{"status":"accepted","simulated":true}`.
   Si el widget expone el cuerpo de la respuesta, comprueba allí el mismo JSON.
   El simulador valida métodos y parámetros sin modelar el estado de la tapa
   ni publicar telemetría. Un método desconocido devuelve `rejected` con
   `reason: "unknown_method"`.
4. Detén el simulador con Ctrl+C antes de conectar la ESP32 con ese token.

Consulta el [contrato RPC de ThingsBoard Cloud](https://thingsboard.io/docs/paas/reference/mqtt-api/rpc/).

Para integrar la ESP32, configura las credenciales en `include/secrets.h`
y usa `THINGSBOARD_MQTT_HOST` si el endpoint difiere del predeterminado.
El firmware conserva MQTT en el puerto 1883. Con el hardware conectado,
valida Wi-Fi, telemetría y ambos RPC desde el dashboard, incluida la
confirmación de posiciones mediante los finales de carrera.

## Respaldo y reconexión

Las telemetrias perdidas por desconexión se conservan en un búfer circular RAM
de 128 registros. Al llenarse se sustituye el registro más antiguo. El búfer
no es persistente ante corte de alimentación.

## Pruebas

```bash
pio test -e native
pio run -e esp32dev
```

Para repetir la integración MQTT local, activa el entorno virtual anterior y
ejecuta:

```bash
python -m pip install -r test/requirements-rpc.txt
python -m unittest discover -s test -p 'test_rpc_simulator.py' -v
```

La suite inicia un broker temporal en loopback y ejecuta el simulador como
proceso independiente. Usa solicitudes y respuestas MQTT reales, sin
credenciales ni acceso a ThingsBoard.

| Comprobación | Resultado |
| --- | --- |
| MQTT local | 5 de 5 casos aprobados. Apertura, cierre, método desconocido, JSON inválido y validación de ambos umbrales. Se comprobó el ID del tópico y el indicador `simulated`. |
| Máquina de estados nativa | 6 de 6 casos aprobados, incluido cierre RPC desde `OPEN` y confirmación por fin de carrera. |
| Compilación ESP32 | `esp32dev` compiló correctamente. |
| Conexión TLS a ThingsBoard Cloud | Verificada en el puerto 8883 con TLS 1.3, sin autenticación MQTT. |
| RPC con ThingsBoard Cloud | El simulador recibió las solicitudes 5 y 6 y registró ambas respuestas con `status: accepted` y `simulated: true`. Queda por confirmar que ambos botones finalizaron sin timeout en el dashboard. |
| Integración física | Pendiente. Incluye P-01 a P-09 y la prueba de desconexión de 30 s. |
