# MedSafe · Informe del prototipo y sus pruebas

**Ensayos del 29 y 30 de noviembre de 2026 · Taller de Sistemas Embebidos · TEC**

MedSafe es un prototipo de caja que mide temperatura e iluminación y ordena el cierre de su tapa cuando el interior queda expuesto a luz intensa. La ESP32 toma la decisión localmente. ThingsBoard permite consultar las lecturas, solicitar la apertura o el cierre y registrar alarmas.

La ESP32 real publicó telemetría y pasó a `CLOSING` durante el ensayo de iluminación. El brazo del servo permaneció inmóvil. Los pulsadores accionados a mano permitieron comprobar cómo el firmware interpreta los extremos del recorrido. La demostración mecánica de extremo a extremo queda abierta.

## Cómo funciona

El LM35 y la fotorresistencia (LDR) entregan señales analógicas. La ESP32 convierte las muestras a °C y a un porcentaje relativo de luz. El porcentaje representa la escala del divisor resistivo y del convertidor analógico-digital. Una medición de iluminancia en lux requeriría calibración. El emulador ejecuta la misma máquina de estados C++ y sustituye los sensores, los interruptores y el movimiento por un modelo virtual.

| Tarea FreeRTOS | Trabajo que realiza | Intercambio de datos |
| --- | --- | --- |
| `TaskSensors` | Adquiere una muestra cada 200 ms nominales. | Sobrescribe la última muestra en `qSensors` y envía una copia con el estado a `qTelemetry`. |
| `TaskSupervision` | Lee los dos finales de carrera y el botón local cada 100 ms nominales. Filtra rebotes. | Envía los cambios a `qInputs`. |
| `TaskControl` | Evalúa muestras, entradas y órdenes cada 100 ms nominales. Determina el estado de la tapa y gobierna el servo y las salidas de alarma. | Consume `qSensors`, `qInputs` y `qRpc`. Devuelve la decisión en `qRpcResponses`. |
| `TaskNetwork` | Gestiona Wi-Fi, la sesión MQTT, la telemetría y los intentos de reconexión. | Publica las muestras y las respuestas RPC con el identificador de la solicitud. |
| `TaskLogger` | Espera eventos y los escribe en el puerto serie. | Consume `qLog`. El mensaje de arranque observado fue `MedSafe FreeRTOS initialized`. |

El control usa un mutex para los cambios de configuración y otro para compartir el estado con adquisición. La [corrección 38640b8](https://github.com/VeroC25/Proyecto_3_Embebidos/commit/38640b8297de8b99bedb8dbaa01e2ea2b56863f9) ajustó `qSensors` a un elemento para conservar la muestra más reciente y vinculó `lidConfirmed` al interruptor correspondiente al estado final. El código de las tareas está en [main.cpp](../src/main.cpp).

### Recorrido de la tapa

| Condición | Respuesta programada |
| --- | --- |
| Arranque con un solo interruptor activo | El de cierre establece `CLOSED` y el de apertura establece `OPEN`. Con ambos activos o ambos libres se inicia en `FAULT`. |
| Orden `openLid` desde `CLOSED` | Pasa a `OPENING`. El interruptor de apertura confirma `OPEN`. |
| Orden `closeLid` desde `OPEN` | Pasa a `CLOSING`. El interruptor de cierre confirma `CLOSED`. |
| Tapa abierta y luz interior ≥ 70 % durante 5 s | Entra en `WARNING`. Tras 2 s de advertencia ordena el cierre. Si durante el aviso la luz cae por debajo del 55 %, vuelve a `OPEN`. |
| Movimiento sin confirmación durante 3 s o ambos interruptores activos | Entra en `FAULT`. Una lectura de luz interior inválida mientras está en `OPEN` también puede producir este estado. |

Los tiempos de la tabla son parámetros del firmware. Las capturas del tablero registran estados puntuales, sin medir esas duraciones. [Máquina de estados](../src/medsafe_state_machine.cpp) · [Configuración](../include/medsafe_config.h)

### Telemetría y órdenes remotas

La ESP32 publica en `v1/devices/me/telemetry`. El tablero usa la temperatura, la iluminación y el estado de la tapa. El firmware mantiene claves como `temperatureC` y `temperature`, o `lidState` y `lid_state`, para los widgets existentes. El campo `sequence` permite seguir el avance de las publicaciones. El emulador identifica sus muestras con `simulated: true`.

ThingsBoard envía los métodos `openLid`, `closeLid`, `setLightThreshold` y `setTemperatureThreshold` por MQTT. El equipo contesta en `v1/devices/me/rpc/response/<id>`. Una respuesta `accepted` indica que el control aceptó la orden. La confirmación de llegada requiere la entrada del final de carrera. La regla **MedSafe - Temperatura alta** activa una advertencia con `temperatureAlarm = true` y la resuelve cuando vuelve a `false`. El umbral inicial es 30 °C. [Red y carga útil](../src/medsafe_network.cpp) · [Regla importable](alarma-temperatura-medsafe.json)

## Montaje del banco

La ESP32 se programó por USB mediante el puente CP2102, detectado en Ubuntu como `/dev/ttyUSB0`. El monitor serie se configuró a 115200 baudios. Se detuvo el emulador para observar la sesión física del dispositivo `MedSafe_ESP32`.

| Elemento | Conexión en el proyecto | Alcance del ensayo |
| --- | --- | --- |
| LDR interior | GPIO36, marcado `SP` en esta placa. Divisor de 3,3 V con resistencia de 10 kΩ hacia alimentación y LDR hacia tierra. | Se varió la luz con un dedo y una linterna. |
| LM35 | Salida analógica a GPIO34 y tierra común. | Se observó la respuesta al contacto con los dedos y lecturas anómalas en otros ensayos. |
| Luz exterior | GPIO35 previsto para la segunda LDR. | Se disponía de una sola LDR. Los valores del indicador exterior se excluyen de los resultados físicos. |
| Posiciones de apertura y cierre | Pulsadores entre GPIO26 o GPIO27, respectivamente, y GND. Entradas con resistencia interna a nivel alto. | Cada pulsador se accionó a mano para representar su extremo de recorrido. |
| Microservo | Señal en GPIO18, alimentación externa de 5 V y tierra común con la ESP32. | Se probó con el brazo libre. Se midieron 5 V en el conector y continuidad de tierra y señal. |
| Botón local, LED y zumbador | GPIO25, GPIO19 y GPIO23, respectivamente. | Asignados en el firmware. Su funcionamiento físico individual queda por verificar. |

**Versión del servo.** En la revisión publicada `38640b8`, el controlador conecta el servo al iniciar, ordena 180°/0° y escribe 90° al detenerlo. En la copia local inspeccionada durante la práctica se vieron 50 Hz, conexión al ordenar movimiento, consignas de 110°/45° y desconexión de la señal al detenerlo. La salida de la terminal acredita el contenido del archivo local. La versión exacta del binario que se usó en el último ensayo queda por identificar. [Controlador publicado](../src/medsafe_esp32_hardware.cpp)

## Pruebas y resultados

### Compilación, pruebas automatizadas y ThingsBoard con hardware emulado

| Ensayo | Resultado registrado |
| --- | --- |
| Compilar para `esp32dev` | PlatformIO informó `SUCCESS`, con 161,76 s de compilación en el equipo de prueba. |
| Máquina de estados en entorno nativo | **6 de 6** pruebas aprobadas. Cubren posición inicial, apertura, cierre por RPC, advertencia por luz con histéresis, tiempo de espera agotado y conflicto de interruptores. |
| Emulación e integración MQTT local | **10 de 10** pruebas de Python aprobadas en 14,035 s. Cuatro cubren el hardware virtual y seis la integración RPC/MQTT, incluidos parámetros y mensajes inválidos. |
| RPC desde el tablero hacia el emulador | La solicitud 18 fue aceptada y se observó `CLOSED → OPENING → OPEN`. Las solicitudes 19 y 20 devolvieron `invalid_state`. La 21 fue aceptada y se observó `OPEN → CLOSING → CLOSED`. En ambos extremos la telemetría indicó `lidConfirmed: true`. |
| Alarma de temperatura en ThingsBoard | La regla generó la advertencia **MedSafe - Temperatura alta** durante la prueba con temperatura elevada. Al enviar 24 °C se recibió `temperatureAlarm: false` y la lista de alarmas mostró el evento resuelto. |

### Pruebas con la ESP32 física

| Ensayo | Acción y observación | Interpretación |
| --- | --- | --- |
| Arranque y enlace | El monitor serie mostró el arranque de MedSafe. En ThingsBoard, `sequence` avanzó de 492 a 1506. | La ESP32 ejecutó el firmware y actualizó la telemetría. Estos dos valores por sí solos no miden el periodo entre muestras. |
| Respuesta de la LDR | Al cubrir el sensor con un dedo se observó 59 %. Con luz directa de una linterna se observó 100 %. | La lectura interior presentó un cambio de 41 puntos porcentuales entre esas condiciones. |
| Respuesta del LM35 | El tablero marcó 12,5 °C inicialmente y después 18,4 °C y 19,1 °C al sostener el sensor. En otras capturas aparecieron 103,2 °C y 330 °C. | Se observó una variación de 6,6 °C en la prueba de contacto. Las lecturas anómalas y la ausencia de un termómetro de referencia dejan la exactitud sin verificar. |
| Realimentación manual | Se observó `CLOSED` con el pulsador de cierre accionado y `OPEN` al representar el extremo de apertura. | Las entradas físicas permitieron representar las posiciones en el banco. Queda por probar que la propia tapa accione ambos interruptores. |
| Exposición a la luz | Se registraron `OPEN` con 65 % y 75 % de luz interior, `WARNING` con 82 % y `CLOSING` con 74 % en capturas de los ensayos. | El control alcanzó la advertencia y la orden de cierre. Las capturas corresponden a distintos instantes y ensayos. |
| Apertura remota y cierre automático con servo | Se pulsó **ABRIR CAJA** desde `CLOSED`. En otro ensayo se provocó el cierre por luz desde `OPEN`. El brazo permaneció inmóvil. Se observó `FAULT` en el banco. | Se comprobó la alimentación y continuidad en reposo. Faltan la medición de los pulsos en GPIO18 durante el movimiento, la tensión bajo carga y la confirmación mecánica. La causa del fallo sigue abierta. |

**Pie de figura para la captura de cierre.** Con 74 % de iluminación interior, ThingsBoard mostró el estado `CLOSING`. Durante el ensayo, el brazo del servo permaneció inmóvil. La captura registra la decisión del controlador y la observación de banco documenta la respuesta del actuador.

## Reproducción y pruebas pendientes

Desde la raíz de esta rama, con PlatformIO, Python, un entorno virtual activo y compilador C++ instalados, se pueden repetir las pruebas locales:

```bash
pio run -e esp32dev
pio test -e native
python -m pip install -r test/requirements-rpc.txt
python -m unittest discover -s test -p 'test_*.py' -v
```

La [guía de ejecución](../GUIA_DE_EJECUCION.md) describe la configuración local de credenciales, el emulador y la carga a la placa. Para reproducir los resultados de esta rama se debe seleccionar `marycruz/correcciones-firmware`. En cada ensayo conviene registrar la revisión cargada y usar un único emisor por dispositivo. Para reproducir la sesión emulada con traza:

```bash
python tools/medsafe_rpc_simulator.py --emulate-hardware --trace-telemetry
```

| Verificación pendiente | Evidencia que permitiría cerrarla |
| --- | --- |
| Ciclo mecánico y RPC con la ESP32 | Identificar el binario, medir la señal en GPIO18 y los 5 V durante `OPENING` y `CLOSING`. Documentar un ciclo completo con la tapa montada, ambos finales accionados mecánicamente y respuesta RPC del dispositivo real. |
| Medición y alarma térmica real | Contrastar el LM35 con un termómetro, registrar la tensión de salida y descartar falsos contactos o saturación. Con lecturas estables, documentar la activación y resolución de la alarma con la placa. |
| Corte de red de 30 s | Mantener la alimentación de la ESP32, interrumpir solo el punto de acceso y registrar por serie la actividad local. Al restablecerlo, verificar la reconexión sin reinicio y revisar secuencias, huecos y `telemetryLostCount`. A 5 muestras/s se generan unas 150 muestras en 30 s. El búfer circular en RAM tiene 128 posiciones, de modo que recuperar toda la ventana requiere verificación. |
| Periodicidad y latencia | Medir las marcas de adquisición antes y durante carga de red. El campo publicado `relativeTimestampMs` corresponde al estado de control. Para medir RPC, cronometrar solicitud y respuesta con el mismo ID y registrar por separado la llegada física al extremo. |
| Segundo canal de iluminación | Instalar una LDR exterior y registrar su respuesta independiente si se mantiene el alcance de dos ubicaciones de la propuesta. |

El resultado alcanzado integra adquisición física, decisiones locales de control y telemetría en la nube. El emulador aportó una prueba reproducible del ciclo completo por MQTT. En el prototipo de banco quedó localizada la diferencia entre la orden de movimiento que reportó la ESP32 y el giro que se esperaba observar en la tapa.
