# MedSafe en Ubuntu

## 1. Abrir el proyecto

En un equipo nuevo, clona la rama del proyecto. Si ya tienes el repositorio, abre la rama `marycruz/correcciones-firmware` y actualízala.

```bash
git clone --branch marycruz/correcciones-firmware https://github.com/VeroC25/Proyecto_3_Embebidos.git
cd Proyecto_3_Embebidos
code .
```

En VS Code, abre la carpeta raíz, donde están `platformio.ini` y el [README](README.md). Ejecuta los comandos de esta guía desde esa carpeta. Si `code` no está en tu terminal, abre la carpeta desde **Archivo → Abrir carpeta** en VS Code.

## 2. Preparar el emulador

```bash
sudo apt install g++ python3-venv python3-gi gir1.2-gtk-4.0 python3-cairo
python3 -m venv .venv-rpc
.venv-rpc/bin/python -m pip install -r tools/requirements-rpc.txt
```

Para abrir la ventana sin cuenta ni conexión a ThingsBoard:

```bash
python3 tools/medsafe_hardware_view.py
```

Usa **Abrir tapa** y **Cerrar tapa** en la ventana. Mueve los tres deslizadores para ver los cambios de temperatura, luz y alarmas. Cierra la ventana para detener la prueba.

## 3. Abrir ThingsBoard y conectar el emulador

1. Inicia sesión en [ThingsBoard Cloud](https://thingsboard.cloud/) con acceso al proyecto. Abre **Dashboards → MedSafe - Monitoreo y Control Inteligente**.
2. Abre **Entities → Devices → MedSafe_ESP32** en otra pestaña. Usa el token de acceso del dispositivo desde la opción **Copy access token**.
3. Detén cualquier otro simulador conectado con ese token y ejecuta:

   ```bash
   PYTHONPATH=/usr/lib/python3/dist-packages .venv-rpc/bin/python tools/medsafe_rpc_simulator.py --gui --trace-telemetry
   ```

4. Pega el token en el prompt oculto. Espera el mensaje `Listo para recibir RPC simuladas.`. Mantén la consola y la ventana abiertas durante la demostración. Cerrar la ventana detiene la sesión MQTT.
5. Mueve los tres sensores. Compara los valores con los widgets y, si hace falta, con **Latest telemetry** en el dispositivo. El firmware y el emulador publican las claves actuales y las claves que consume el dashboard original.
6. Pulsa `openLid` en el dashboard, espera `OPEN`, pulsa `closeLid` y espera `CLOSED`. La ventana local muestra las transiciones.

Usa el prompt oculto para introducir el token. Mantén las credenciales fuera del historial, del repositorio y de las capturas.

## 4. Demostrar cierre automático y alarma

### Cierre por luz

Deja la luz interior por debajo del 55 % y abre la tapa desde el dashboard. Una vez en `OPEN`, sube la luz interior a **80 %** y mantenla ahí. Con los umbrales iniciales, después de **5 s** aparece `WARNING`, **2 s** después empieza `CLOSING` y el final de carrera virtual confirma `CLOSED`. El registro MQTT muestra la secuencia completa. Baja la luz interior antes de repetir la apertura.

### Alarma de temperatura en ThingsBoard

Importa una vez la [regla de alarma](docs/alarma-temperatura-medsafe.json) con una cuenta de administrador del tenant. En ThingsBoard usa **Monitor → Alarms → Alarm rules → Add alarm rule → Import alarm rule**, selecciona el archivo y asigna la regla al dispositivo **MedSafe_ESP32**. Si ya existe una regla equivalente en ese dispositivo, puedes usarla para la demostración. [Guía oficial de importación](https://thingsboard.io/docs/paas/recipes/create-clear-alarms/)

La regla propuesta lee `temperatureAlarm`, por lo que sigue el umbral que se ajuste mediante RPC. Con el umbral inicial de **30 °C**:

1. Ajusta **24 °C** y después **35 °C** en la ventana. Comprueba `temperatureAlarm: true` en **Latest telemetry** y **MedSafe - Temperatura alta** activa en la pestaña **Alarms**.
2. Vuelve a **24 °C**. Comprueba `temperatureAlarm: false` y que la alarma pase a **Cleared**. Si la pestaña filtra solo alarmas activas, incluye las resueltas para verla.
3. Guarda una captura o grabación del ciclo de cierre por luz y de la alarma de ThingsBoard. Para mostrar el aviso de **2 s**, usa una grabación o la traza MQTT. Anota que la evidencia corresponde al emulador.

Si aparece `temperatureAlarm: true` en **Latest telemetry** pero falta la alarma, abre **Monitor → Alarms → Alarm rules** y verifica que **MedSafe - Temperatura alta** esté asignada a **MedSafe_ESP32**. Revisa **Events** en la regla para ver errores. Si no puedes importar el archivo, crea la regla en la interfaz con un argumento **Latest telemetry** para `temperatureAlarm`, una condición simple **Boolean = true** con severidad **Warning** y una condición de limpieza **Boolean = false**. Después de guardar, baja a 24 °C y vuelve a subir a 35 °C para que la regla reciba una actualización. [Configuración de reglas](https://thingsboard.io/docs/paas/user-guide/alarm-rules/)

La telemetría, los botones del dashboard y el cierre automático ya fueron comprobados por el usuario. La suite local verifica el cierre automático y la señal de temperatura por MQTT. Se confirmó la activación en ThingsBoard Cloud para `MedSafe_ESP32` a 35.5 °C con severidad `Warning`. El usuario confirmó que, al bajar la temperatura, ThingsBoard cambió la alarma a `Cleared`.

## 5. Repetir pruebas y compilar la ESP32

```bash
.venv-rpc/bin/python -m pip install -r test/requirements-rpc.txt
.venv-rpc/bin/python -m unittest discover -s test -p 'test_*.py' -v
pio test -e native
pio run -e esp32dev
```

Instala la extensión **PlatformIO IDE** en VS Code si aún no tienes PlatformIO. Si `pio` solo está disponible en la terminal de PlatformIO, ejecuta allí los dos últimos comandos.

Cuando la placa y los periféricos estén listos, copia `include/secrets.h.example` a `include/secrets.h` y completa las credenciales locales. Detén el emulador y, con la ESP32 conectada, usa:

```bash
pio run -e esp32dev -t upload
pio device monitor -b 115200
```

El [informe de ensayos](docs/informe-medsafe.md) recoge los resultados con la ESP32, la LDR interior, el LM35, los pulsadores y el servo. En el banco se observó la orden de cierre, con el brazo del servo inmóvil. Quedan por verificar el ciclo mecánico, la exactitud del canal térmico, los tiempos y la reconexión tras una desconexión de 30 segundos.
