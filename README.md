# Proyecto_3_Embebidos
MedSafe: Sistema IoT de monitoreo ambiental y cierre automático de una caja para almacenamiento de medicamentos

Consulta la [guía de ejecución y demostración](GUIA_DE_EJECUCION.md) para instalar, abrir el emulador y configurar la alarma en ThingsBoard.

## Estado

La ESP32 física envió telemetría y el tablero registró la orden de cierre por luz. El servo permaneció inmóvil durante el ensayo de banco. El [informe del prototipo y sus pruebas](docs/informe-medsafe.md) reúne el montaje, los resultados medidos, las pruebas del emulador y las verificaciones pendientes.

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

### Emular el hardware en Ubuntu

Con `g++` instalado, inicia el simulador en modo hardware virtual. Este modo
compila y ejecuta la misma máquina de estados C++ que usa la ESP32.

```bash
.venv-rpc/bin/python tools/medsafe_rpc_simulator.py --emulate-hardware
```

Introduce el token en el prompt oculto. Usa un dispositivo de prueba si
necesitas mantener las series históricas del dispositivo real libres de datos
simulados. El modo publica las claves existentes de temperatura, iluminación
y estado de la tapa con `simulated: true`, junto con los finales de carrera y
las alarmas virtuales. El simulador publica el estado inicial y los cambios.
Agrupa los cambios de los deslizadores en envíos con al menos un segundo de
separación, con envío inmediato cuando cambia el estado de la tapa.

La tapa virtual arranca en `CLOSED`. Pulsa `openLid` y espera a que el dashboard
muestre `OPEN` antes de pulsar `closeLid`. Los RPC aceptados devuelven
`OPENING` o `CLOSING`. La posición final se confirma por telemetría cuando
el servo virtual alcanza el final de carrera, tras aproximadamente 800 ms.
Si la posición actual impide la operación, el RPC devuelve `invalid_state`.

Puedes combinar el modo con estas opciones:

| Opciones | Comportamiento esperado |
| --- | --- |
| `--light-inside 80` | Al abrir, la luz sostenida activa `WARNING` tras 5 s y el cierre automático 2 s después. |
| `--temperature 35` | Activa la alarma de temperatura con el umbral inicial de 30 °C. |
| `--scenario stalled` | Al pedir apertura, el servo virtual queda atascado y la máquina entra en `FAULT` a los 3 s. |
| `--scenario switch-conflict` | Ambos finales de carrera se activan al inicio y la máquina entra en `FAULT`. |
| `--local --port 1883` | Usa un broker MQTT en loopback sin credenciales. |

### Ver el emulador en una ventana

En el escritorio de Ubuntu, la vista requiere `g++`, `python3-gi`,
`gir1.2-gtk-4.0` y `python3-cairo`. Para abrir la ventana con botones
locales y sin conexión a ThingsBoard:

```bash
python3 tools/medsafe_hardware_view.py
```

Puedes pasar las mismas opciones de temperatura, iluminación y fallos.
La ventana muestra el recorrido animado de la tapa, las lecturas de los
sensores, los finales de carrera y las alarmas.

Para ver en vivo los comandos que envía ThingsBoard, detén el simulador
anterior y ejecuta:

```bash
PYTHONPATH=/usr/lib/python3/dist-packages .venv-rpc/bin/python tools/medsafe_rpc_simulator.py --gui
```

Introduce el token en el prompt oculto y espera el mensaje de suscripción.
Mueve los deslizadores de **temperatura**, **luz interior** y **luz exterior**.
Los widgets de ThingsBoard que leen `temperatureC`, `lightInsidePct` y
`lightOutsidePct` muestran los valores nuevos al recibir telemetría. Por
ejemplo, sube la temperatura a 35 °C para activar la alarma. Con la tapa
abierta, mantén la luz interior en 80 % para ver el aviso y el cierre
automático con los umbrales iniciales. Cerrar la ventana detiene la sesión MQTT.

La telemetría del dispositivo en ThingsBoard mostró valores históricos en
`light_inside`, `light_outside` y `lid_state`, junto a las claves actuales.
Para mantener la compatibilidad con los widgets existentes, el emulador y el
firmware publican ambas convenciones, incluido `temperature` como alias de
`temperatureC`. Los widgets nuevos pueden usar las claves actuales.

Si necesitas verificar la publicación, añade `--trace-telemetry` para mostrar
los mensajes confirmados por el broker MQTT. En ThingsBoard abre
**Entities → Devices → MedSafe_ESP32 → Latest telemetry** para comprobar los
valores y la hora de actualización de cada clave.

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
python -m unittest discover -s test -p 'test_*.py' -v
```

La suite inicia un broker temporal en loopback y ejecuta el simulador en modo
hardware virtual como proceso independiente. Los escenarios del hardware
también se prueban con un reloj controlado. Las pruebas locales requieren
`g++` y se ejecutan sin credenciales ni acceso a ThingsBoard.

| Comprobación | Resultado |
| --- | --- |
| MQTT local con hardware virtual | 6 de 6 casos aprobados. Incluye apertura y cierre por RPC, cierre automático por luz, activación y limpieza de la señal de temperatura por telemetría, método desconocido, JSON inválido y umbrales. |
| Hardware virtual | 4 de 4 casos aprobados. Cierre automático por luz, alarma de temperatura, servo atascado y finales de carrera contradictorios. |
| Máquina de estados nativa | 6 de 6 casos aprobados, incluido cierre RPC desde `OPEN` y confirmación por fin de carrera. |
| Compilación ESP32 | `esp32dev` compiló correctamente. |
| Conexión TLS a ThingsBoard Cloud | Verificada en el puerto 8883 con TLS 1.3, sin autenticación MQTT. |
| RPC con ThingsBoard Cloud | El simulador recibió las solicitudes 5 y 6 y registró ambas respuestas con `status: accepted` y `simulated: true`. |
| RPC con hardware virtual en ThingsBoard Cloud | El usuario confirmó el funcionamiento de `openLid` y `closeLid` en el dashboard con el emulador. |
| Telemetría del hardware virtual en el dashboard | El usuario confirmó que los widgets reflejan los cambios del emulador. |
| Regla de alarma de ThingsBoard | JSON importable incluido. El usuario confirmó el cierre automático. La activación y limpieza de la señal `temperatureAlarm` se verificaron por MQTT local. En ThingsBoard Cloud se observó la alarma de severidad `Warning` para `MedSafe_ESP32` a 35.5 °C. El usuario confirmó que la alarma pasó a `Cleared` al bajar la temperatura. |
| Integración física | Parcial. Se observaron telemetría, respuesta de la LDR y del LM35, entradas de posición manuales y cierre ordenado por luz. Quedan pendientes la validación térmica, el movimiento mecánico, la reconexión tras 30 s y la medición de tiempos. [Resultados de banco](docs/informe-medsafe.md) |
