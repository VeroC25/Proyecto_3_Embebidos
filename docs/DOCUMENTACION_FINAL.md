# MedSafe — Documentación técnica de la versión integrada

**Institución:** Instituto Tecnológico de Costa Rica (TEC)  
**Curso:** Taller de Sistemas Embebidos — III Proyecto IoT4ODS, II semestre de 2026  
**Equipo:** Verónica Cambronero Solano y Marycruz Fallas Barquero  
**Plataforma:** ESP32-WROOM-32, Arduino/PlatformIO, FreeRTOS, MQTT y ThingsBoard Cloud  
**Corte de la documentación:** 7 de diciembre de 2026

> **Estado de la entrega:** el repositorio reúne el firmware, la máquina de estados, las pruebas automatizadas, el emulador y la documentación del prototipo físico. **No se afirma que el ciclo mecánico completo ni la prueba de interrupción de red de 30 segundos estén validados.** Los resultados se clasifican por su origen (software, emulación o banco físico).

## 1. Problema y objetivos

MedSafe propone una caja supervisada para almacenamiento de medicamentos como demostrador académico relacionado con el **ODS 3, Salud y bienestar**. Monitorea temperatura e iluminación y emite una orden local de cierre cuando una tapa abierta permanece expuesta a iluminación elevada. Además, permite observar el estado del dispositivo y enviar órdenes desde ThingsBoard.

La prioridad de diseño es que **la decisión de protección se ejecute en la ESP32 sin depender de Internet**. ThingsBoard es un sistema de supervisión y control remoto, no el controlador de seguridad. El prototipo **no certifica condiciones farmacéuticas**: el LM35 y la LDR no se calibraron metrológicamente; los porcentajes de iluminación no equivalen a lux y los umbrales son experimentales.

Los objetivos funcionales son: adquisición de variables ambientales, decisión autónoma sobre la tapa, control local y remoto, telemetría MQTT, alarmas, y funcionamiento degradado durante pérdida de red con reconexión. El último punto dispone de implementación, pero su ensayo físico de 30 s sigue pendiente en el informe disponible.

## 2. Alcance y trazabilidad con los requisitos

| Requisito del proyecto | Implementación/evidencia | Estado documentado |
| --- | --- | --- |
| ESP32 y FreeRTOS con al menos 5 tareas | Cinco tareas creadas en `src/main.cpp` | Implementado; compilación documentada |
| Colas y semáforos/mutexes | Seis colas y dos mutexes en `setup()` | Implementado en firmware |
| Publicación MQTT | `ThingsBoardNetwork` y mensajes a `v1/devices/me/telemetry` | Emulador y telemetría física observados |
| Comandos RPC desde ThingsBoard | `openLid`, `closeLid` y ajuste de umbrales | Ciclo completo en emulador; integración física parcial |
| Al menos una alarma | `temperatureAlarm` y regla JSON importable | Activación y resolución verificadas con emulador |
| Red desconectada 30 s, control local y reconexión | Tarea de red separada, reintentos y búfer RAM | Diseño implementado; prueba física de 30 s pendiente |
| Solución asociada con un ODS | Protección y monitoreo de una caja de medicamentos (ODS 3) | Propuesta y prototipo académico |
| Actuación física | GPIO18, `ESP32Servo` y finales de carrera | Se ordenó movimiento; brazo del servo no giró en el banco documentado |

## 3. Arquitectura del sistema

```mermaid
flowchart LR
    A["LM35 + LDR"] --> B["TaskSensors"]
    B --> C["qSensors (última muestra)"]
    C --> D["TaskControl + LidStateMachine"]
    E["Finales de carrera + botón"] --> F["TaskSupervision"]
    F --> G["qInputs"]
    G --> D
    D --> H["Servo, LED, buzzer"]
    B --> I["qTelemetry"]
    I --> J["TaskNetwork"]
    J <--> K["Wi-Fi / MQTT / ThingsBoard"]
    K --> L["qRpc"]
    L --> D
    D --> M["qRpcResponses"]
    M --> J
    D --> N["qLog"]
    N --> O["TaskLogger / Serial"]
```

### Tareas FreeRTOS

| Nombre | Prioridad | Activación nominal | Responsabilidad |
| --- | ---: | --- | --- |
| `TaskSensors` | 5 | Cada 200 ms | Leer ADC, actualizar muestra reciente, producir telemetría |
| `TaskControl` | 4 | Cada 100 ms | Consumir comandos y entradas, evaluar estados, ordenar salidas |
| `TaskSupervision` | 3 | Cada 100 ms | Detectar pulsadores y finales de carrera, filtrar rebotes de 30 ms |
| `TaskNetwork` | 2 | Ciclo de 50 ms | Servicio Wi-Fi/MQTT, respuestas RPC, publicación y recuperación de telemetría |
| `TaskLogger` | 1 | Espera de cola hasta 1000 ms | Emitir eventos de depuración por serie |

Se usa `vTaskDelayUntil()` para la periodicidad nominal. **Estos períodos no son mediciones de jitter o latencia:** falta instrumentación sobre el dispositivo.

### Intercambio y protección de datos

| Recurso | Tamaño | Función |
| --- | ---: | --- |
| `qSensors` | 1 | Conserva la última muestra; `xQueueOverwrite()` reemplaza datos antiguos |
| `qTelemetry` | 16 | Desacopla adquisición y tarea de red |
| `qRpc` | 8 | Traslada solicitudes MQTT al controlador |
| `qRpcResponses` | 8 | Traslada decisiones RPC hacia la red |
| `qInputs` | 16 | Eventos de botones y finales de carrera |
| `qLog` | 32 | Registros de depuración |
| `configMutex` | — | Protege cambios de configuración |
| `statusMutex` | — | Protege el estado compartido entre control y adquisición |

La corrección registrada en el commit `38640b8` cambió `qSensors` de dos posiciones a una; esto es consistente con el uso previsto de `xQueueOverwrite()`. En el mismo commit se ajustó `lidConfirmed` para requerir que el final de carrera corresponda al estado `OPEN` o `CLOSED`.

### Separación entre lógica y periféricos

`HardwareInterface` define el contrato de lectura y actuación. `Esp32Hardware` lo implementa con GPIO/ADC/servo reales; `tools/medsafe_virtual_hardware.cpp` implementa un modelo para probar la **misma máquina de estados C++** fuera de la placa. El emulador **no ejecuta el planificador FreeRTOS de la ESP32**.

## 4. Máquina de estados y decisiones

Estados: `CLOSED`, `OPENING`, `OPEN`, `WARNING`, `CLOSING` y `FAULT`.

| Evento o condición | Cambio o comportamiento |
| --- | --- |
| Inicio con solo GPIO27 activo | `CLOSED` |
| Inicio con solo GPIO26 activo | `OPEN` |
| Inicio sin extremos activos o con ambos activos | `FAULT` |
| `openLid` cuando está `CLOSED` | `OPENING`; el GPIO26 confirma `OPEN` |
| `closeLid` cuando está `OPEN` | `CLOSING`; el GPIO27 confirma `CLOSED` |
| Tapa abierta, luz interior >= 70 % durante 5 s | `WARNING` |
| `WARNING` durante 2 s sin cancelación | `CLOSING` |
| En `WARNING`, iluminación < 55 % | Regresa a `OPEN` |
| Movimiento sin final correspondiente durante 3 s | `FAULT` |
| Interruptores contradictorios o lectura interior inválida estando abierta | `FAULT` |

Se aplican **histéresis** (70 % de activación y 55 % de liberación) y **confirmación temporal** (5 s) para reducir decisiones ante fluctuaciones. La advertencia dura 2 s. Los valores son de demostración y **no límites de conservación aprobados para medicamentos**.

**Distinción crucial:** `OPENING` y `CLOSING` representan órdenes de movimiento. La confirmación física solo se considera válida cuando el final de carrera correspondiente detecta el extremo. Una respuesta RPC `accepted` confirma aceptación lógica, **no éxito mecánico**.

## 5. Cableado previsto y montaje observado

| Elemento | Pin ESP32 | Observación |
| --- | --- | --- |
| LM35 (salida analógica) | GPIO34 | Alimentación prevista 5 V y tierra común; requiere contraste con instrumento |
| LDR interior | GPIO36 (SP) | Divisor 3V3 → 10 kΩ → GPIO36 → LDR → GND |
| LDR exterior | GPIO35 | **Prevista**, no disponible físicamente en el banco documentado |
| Microservo MG90S | GPIO18 | Señal de control, alimentación **externa 5 V** y GND compartido |
| Final de tapa abierta | GPIO26 | Pulsador a GND, entrada con `INPUT_PULLUP` |
| Final de tapa cerrada | GPIO27 | Pulsador a GND, entrada con `INPUT_PULLUP` |
| Botón local | GPIO25 | Pulsador a GND |
| LED de alarma | GPIO19 | Salida digital |
| Zumbador | GPIO23 | Salida digital |

Los extremos se simularon con pulsadores manuales en el ensayo; aún falta verificar que la propia caja accione ambos interruptores. Para una primera prueba de servo se recomienda **brazo libre**, alimentación revisada y ausencia de obstáculos. No energizar el servo desde 3,3 V de la ESP32.

La LDR entrega un porcentaje relativo calculado a partir del ADC de 12 bits, no lux. Para el LM35, el firmware realiza una conversión nominal según 10 mV/°C, sin correcciones de calibración del ADC.

## 6. Comunicaciones, telemetría y alarma

- Broker previsto: `mqtt.thingsboard.cloud` (configurable en `include/secrets.h`).
- Firmware ESP32 publicado: MQTT sobre puerto **1883 sin TLS**. Esta es una limitación de seguridad; no confundirlo con el simulador Python, que utiliza TLS en 8883 por defecto.
- Publicación: `v1/devices/me/telemetry`.
- Suscripción RPC: `v1/devices/me/rpc/request/+`.
- Respuesta RPC: `v1/devices/me/rpc/response/<id>`.
- Métodos: `openLid`, `closeLid`, `setLightThreshold` y `setTemperatureThreshold`; los dos últimos reciben parámetro numérico.

Las claves publicadas incluyen `temperatureC`, `lightInsidePct`, `lightOutsidePct`, `lidState`, `lidConfirmed`, `temperatureAlarm`, `lightAlarm`, `networkConnected`, `sequence` y `telemetryLostCount`. Para conservar widgets creados anteriormente se publican también los alias `temperature`, `light_inside`, `light_outside` y `lid_state`. **Los alias de luz exterior no implican un sensor exterior instalado.**

La regla `docs/alarma-temperatura-medsafe.json` crea una alarma de severidad `WARNING` cuando `temperatureAlarm == true` y la resuelve cuando pasa a `false`. El umbral inicial en firmware es 30 °C. El emulador añade `simulated: true` a sus mensajes.

### Manejo de desconexiones

El firmware utiliza reconexión Wi-Fi, intentos MQTT separados al menos 5 s y un búfer circular RAM de **128 registros**. Al llenarse, descarta el más antiguo e incrementa `telemetryLostCount`. **No conserva datos después de perder alimentación**.

A una adquisición nominal de 5 muestras/s, una interrupción de 30 s genera aproximadamente 150 muestras: 128 registros retienen **25,6 s** de ese flujo, menos de los 30 s solicitados. La continuidad local es una propiedad de arquitectura; el comportamiento real durante el corte de enrutador **debe comprobarse experimentalmente**. Tampoco se han medido jitter ni latencia de reconexión.

## 7. Instalación y pruebas reproducibles

**Sistema usado:** Ubuntu; ESP32 conectada anteriormente mediante CP2102 en `/dev/ttyUSB0` (el puerto puede variar); monitor serie a 115200 baudios. Para reproducir la versión integrada, trabajar desde `main` tras su integración.

### Preparar y compilar

```bash
# Clonar la versión integrada publicada del repositorio.
git clone https://github.com/VeroC25/Proyecto_3_Embebidos.git
cd Proyecto_3_Embebidos

# Confirmar que PlatformIO compila tanto el firmware como la lógica nativa.
pio run -e esp32dev
pio test -e native
```

### Configurar credenciales y cargar en la placa

```bash
# Crear el archivo privado; nunca se debe versionar.
cp include/secrets.h.example include/secrets.h

# Listar puertos para detectar el CP2102 y no confundirlo con un Arduino Uno.
pio device list

# Cargar en el puerto detectado y abrir monitor de arranque.
pio run -e esp32dev -t upload --upload-port /dev/ttyUSB0
pio device monitor -p /dev/ttyUSB0 -b 115200
```

Editar localmente `include/secrets.h` con credenciales Wi-Fi y token ThingsBoard; no mostrar sus valores en capturas ni registros. **Antes de reiniciar para una prueba válida**, activar solo el pulsador de cierre GPIO27, dejar GPIO26 libre y comprobar que el servo está seguro. Con los finales de carrera desconectados el firmware puede iniciar en `FAULT`.

### Emulación sin placa y simulador conectado a ThingsBoard

```bash
# Instalar dependencias gráficas y preparar un entorno Python aislado.
sudo apt install g++ python3-venv python3-gi gir1.2-gtk-4.0 python3-cairo
python3 -m venv .venv-rpc
.venv-rpc/bin/python -m pip install -r tools/requirements-rpc.txt

# Mostrar la tapa virtual sin acceder a la nube.
python3 tools/medsafe_hardware_view.py

# Alternativa: simulador gráfico con MQTT/TLS y telemetría trazable.
PYTHONPATH=/usr/lib/python3/dist-packages .venv-rpc/bin/python \
  tools/medsafe_rpc_simulator.py --gui --trace-telemetry
```

El simulador solicita el token de forma oculta si no está en el entorno. Para las pruebas de MQTT remoto, **no ejecutar a la vez el simulador y la ESP32 real con el mismo token/dispositivo**. En el dashboard `MedSafe - Monitoreo y Control Inteligente`, abrir la tapa, elevar la luz virtual a 80 % y observar `OPEN → WARNING → CLOSING → CLOSED`; después provocar y resolver la alarma térmica con 35 °C y 24 °C. Esta secuencia **solo prueba el modelo virtual**.

### Pruebas de regresión

```bash
# Ejecutar pruebas de hardware virtual y de comunicación MQTT local.
.venv-rpc/bin/python -m pip install -r test/requirements-rpc.txt
.venv-rpc/bin/python -m unittest discover -s test -p 'test_*.py' -v
pio test -e native
```

## 8. Resultados registrados (no inventados)

| Entorno | Ensayo y evidencia reportada | Alcance |
| --- | --- | --- |
| PlatformIO / ESP32 | Compilación `esp32dev` finalizada con `SUCCESS`; en la sesión del 7-dic se informó 52 332 B RAM (16,0 %) y 927 727 B Flash (70,8 %) | Compilación; no mide comportamiento físico |
| Pruebas nativas | 6/6 casos de máquina de estados aprobados, según informe de banco | Lógica C++ sin ESP32 |
| Pruebas Python locales | 10/10 casos (4 del emulador, 6 de integración MQTT/RPC), según informe | Hardware virtual y broker de prueba |
| ThingsBoard + emulador | RPC de apertura/cierre, estados y alarma activada/resuelta | No equivale a servo real |
| ESP32 física | Arranque, telemetría y cambio de LDR observados; `sequence` 492 → 1506 | Verifica enlace y variación del sensor, no tasa medida |
| LDR física | 59 % cubierta y 100 % con linterna | Escala relativa; sin lux |
| LM35 físico | Lecturas 12,5 °C, 18,4 °C y 19,1 °C; también 103,2 °C y 330 °C anómalos | Exactitud no validada |
| Entradas físicas | Pulsadores manuales simularon estados `OPEN` y `CLOSED` | Falta confirmación mecánica por tapa |
| Cierre por luz, banco | `WARNING` y `CLOSING` observados | Orden lógica; servo inmóvil |
| Desconexión del router durante 30 s | **No documentada como aprobada** | Pendiente de prueba |

**Fuente del detalle experimental:** [informe de banco](informe-medsafe.md). Las pruebas reportadas allí fueron realizadas antes de esta integración documental; actualizar números solo con nuevas trazas reproducibles.

## 9. Limitaciones, riesgos y continuidad

1. **Servo:** en los ensayos de banco el brazo no giró. Se verificaron 5 V en reposo y continuidad; falta medir ancho de pulso PWM en GPIO18 durante `OPENING/CLOSING` y tensión de 5 V bajo carga. El Arduino Uno como lector reportó 0 µs en una prueba de GPIO18; esto no permite identificar por sí solo la causa. La versión de código cargada en el ensayo debe identificarse antes de concluir.
2. **`stopServo()`:** el código publicado escribe 90° al detenerse; para un servo posicional eso es otra consigna angular, no necesariamente una desconexión eléctrica. Debe confirmarse el comportamiento del mecanismo real.
3. **Térmica:** lecturas LM35 anómalas y ausencia de termómetro patrón; requiere comprobación de conexionado y calibración.
4. **Iluminación exterior:** canal previsto pero sin segunda LDR en la validación física documentada.
5. **Red de 30 segundos:** reconexión y continuidad sin reinicio pendientes de prueba física; el búfer de 128 posiciones puede perder muestras.
6. **Ciberseguridad:** el firmware usa MQTT 1883 sin TLS; antes de un despliegue externo se debe implementar TLS, aprovisionamiento seguro y protección del dispositivo.
7. **Confiabilidad:** faltan métricas de latencia RPC, jitter, tiempos reales de apertura/cierre y pruebas prolongadas.
8. **Posición inicial:** sin final de carrera accionado, la máquina comienza en `FAULT`. Esto debe explicarse en la demo y revisarse para una futura recuperación controlada.

### Protocolo propuesto para cerrar la validación

Mantener la placa alimentada, observar GPIO27 activo y GPIO26 inactivo al inicio; comprobar lectura de LDR y LM35; registrar apertura por botón local y RPC, PWM y contacto del final de carrera; sostener iluminación interior alta y registrar `WARNING`, `CLOSING` y posición real; interrumpir solo el enrutador por 30 s, observar continuidad local y verificar reconexión sin reinicio; comparar `sequence` y `telemetryLostCount`. No presentar como aprobado ningún paso sin una observación reproducible.

## 10. Estructura del repositorio y contribuciones

| Archivo o carpeta | Responsabilidad |
| --- | --- |
| `src/main.cpp` | Creación de tareas, colas, mutexes y control general |
| `src/medsafe_state_machine.cpp` | Máquina de estados y validaciones |
| `src/medsafe_network.cpp` | Wi-Fi, MQTT, RPC, telemetría y búfer |
| `src/medsafe_esp32_hardware.cpp` | Lecturas ADC, GPIO y servo |
| `include/medsafe_*.h` | Tipos, contrato de hardware y configuración |
| `tools/` | Emulación C++/Python y GUI |
| `test/` | Casos nativos y pruebas de integración |
| `docs/alarma-temperatura-medsafe.json` | Configuración importable de alarma |
| `docs/informe-medsafe.md` | Registro de ensayos físicos y resultados |
| `GUIA_DE_EJECUCION.md` | Guía operativa y demostración |

Los commits muestran que la rama `feature/medsafe-iot-freertos` creó la base de firmware, simulador e integración de ThingsBoard, y que `marycruz/correcciones-firmware` añadió correcciones puntuales y el informe de ensayos físicos. La atribución precisa de cada contribución personal debe acordarla el equipo; el historial de Git preserva ambas líneas de trabajo.

**Fuentes primarias:** código y pruebas de este repositorio, [guía de ejecución](../GUIA_DE_EJECUCION.md) e [informe de banco](informe-medsafe.md). Documentación técnica: [FreeRTOS](https://www.freertos.org/Documentation/00-Overview), [API MQTT de ThingsBoard](https://thingsboard.io/docs/paas/reference/mqtt-api/), [PlatformIO](https://docs.platformio.org/).
