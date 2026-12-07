# MedSafe — Sistema IoT de monitoreo ambiental y control de tapa

**Proyecto III · Taller de Sistemas Embebidos · TEC · 2026**

MedSafe es un prototipo académico de caja para medicamentos basado en **ESP32-WROOM-32, FreeRTOS, MQTT y ThingsBoard Cloud**. Supervisa temperatura e iluminación y ejecuta una máquina de estados local para ordenar el cierre por exposición sostenida a la luz. Incorpora apertura/cierre local o mediante RPC, alarma térmica y emulación de hardware para pruebas reproducibles. Se relaciona con el **ODS 3 (Salud y bienestar)**; no es un sistema de conservación farmacéutica certificado.

## Documentación de la entrega

- **[Artículo científico IEEE](Articulo%20cientifico%20IEEE.pdf):** documento académico del proyecto MedSafe en formato PDF.
- **[Documentación técnica final](docs/DOCUMENTACION_FINAL.md):** objetivos, requisitos, arquitectura, FreeRTOS, colas, pinout, comunicaciones, decisiones de diseño, pruebas, limitaciones y mejoras pendientes.
- **[Informe de ensayos del prototipo](docs/informe-medsafe.md):** resultados de banco del 29 y 30 de noviembre, sensores físicos, MQTT, pulsadores y diagnóstico del servo.
- **[Guía de ejecución y demostración](GUIA_DE_EJECUCION.md):** instalación, simulador, ThingsBoard y pruebas de la ESP32.
- **[Regla de alarma de ThingsBoard](docs/alarma-temperatura-medsafe.json):** JSON de importación.

## Estado de validación

| Componente | Resultado registrado |
| --- | --- |
| Compilación `esp32dev` | `SUCCESS`; sesión del 7-dic-2026: 16,0 % RAM y 70,8 % Flash |
| Máquina de estados (nativa) | 6/6 pruebas aprobadas, según informe |
| Integración y emulador (Python) | 10/10 pruebas aprobadas, según informe |
| ThingsBoard + emulador | Telemetría, RPC, cierre por luz y alarma activada/resuelta |
| ESP32 física | Arranque, telemetría, LDR, LM35 y finales de carrera accionados manualmente observados |
| Servo MG90S | **Pendiente:** el brazo no se movió en el ensayo registrado |
| Red fuera de servicio 30 s | **Pendiente:** falta validar experimentalmente reconexión y pérdidas |

No equiparar una orden de apertura/cierre ni un mensaje RPC `accepted` con movimiento físico confirmado. La integración mecánica completa no está demostrada.

## Estructura

```text
include/             Configuración, tipos, interfaces y ejemplo de credenciales
src/main.cpp         Cinco tareas FreeRTOS, seis colas y dos mutexes
src/medsafe_*.cpp    Máquina de estados, hardware y MQTT
tools/               Simulador Python, hardware virtual C++ y vista GTK
test/                Pruebas de máquina de estados y MQTT
docs/                Informe de banco, documentación final y regla de alarma
platformio.ini       Entornos esp32dev y native
```

## Uso rápido (Ubuntu)

Desde la raíz del repositorio:

```bash
# Compilar y ejecutar pruebas nativas de la máquina de estados.
pio run -e esp32dev
pio test -e native

# Crear el archivo privado de credenciales para la ESP32.
cp include/secrets.h.example include/secrets.h

# Detectar el puerto CP2102 antes de programar la ESP32.
pio device list
pio run -e esp32dev -t upload --upload-port /dev/ttyUSB0
pio device monitor -p /dev/ttyUSB0 -b 115200
```

Editar `include/secrets.h` localmente y mantener SSID, contraseña y token fuera de Git, capturas y registros. El nombre `/dev/ttyUSB0` es un **ejemplo**: puede cambiar al reconectar la placa. Antes de la prueba física, energizar el servo con 5 V externos y GND compartido; iniciar con **solo GPIO27 (final de cierre) activo**, GPIO26 liberado y brazo libre.

Para el emulador visual sin servicios en la nube:

```bash
# Preparar dependencias del emulador gráfico.
sudo apt install g++ python3-venv python3-gi gir1.2-gtk-4.0 python3-cairo
python3 tools/medsafe_hardware_view.py
```

Para el emulador integrado con ThingsBoard:

```bash
# Preparar las dependencias Python en un entorno aislado.
python3 -m venv .venv-rpc
.venv-rpc/bin/python -m pip install -r tools/requirements-rpc.txt

# Ejecutar la vista gráfica y el cliente MQTT con petición oculta del token.
PYTHONPATH=/usr/lib/python3/dist-packages .venv-rpc/bin/python tools/medsafe_rpc_simulator.py --gui --trace-telemetry
```

**No utilizar el emulador y la ESP32 simultáneamente con el mismo dispositivo/token de ThingsBoard.** El emulador identifica sus muestras con `simulated: true`.

## Arquitectura breve

- `TaskSensors` (prioridad 5): ADC y telemetría cada 200 ms.
- `TaskControl` (prioridad 4): máquina de estados y salidas cada 100 ms.
- `TaskSupervision` (prioridad 3): finales y botón local cada 100 ms.
- `TaskNetwork` (prioridad 2): Wi-Fi/MQTT, RPC y reintentos.
- `TaskLogger` (prioridad 1): eventos por serie.

La tapa sigue `CLOSED → OPENING → OPEN → WARNING → CLOSING → CLOSED` si los finales se confirman. Con luz interior ≥70 % durante 5 s, se advierte por 2 s y se ordena cierre. La luz <55 % cancela la advertencia. Un movimiento sin confirmación durante 3 s o extremos contradictorios conduce a `FAULT`.

## Limitaciones de seguridad y exactitud

El firmware ESP32 publicado utiliza MQTT **sin TLS por el puerto 1883**; el emulador usa TLS 8883 por defecto. El búfer RAM conserva hasta 128 registros, por lo que puede perder datos en 30 s de desconexión si se generan 5 muestras/s. Las mediciones físicas no están calibradas para fines sanitarios.

El desarrollo de firmware, la emulación y las correcciones del montaje se conservan en sus ramas históricas. La rama `main` reúne la versión integrada para la entrega.
