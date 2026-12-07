"""Ventana GTK del hardware virtual de MedSafe."""

import argparse
from io import BytesIO
import math
import sys

import cairo
import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Gdk", "4.0")
from gi.repository import Gdk, GLib, Gtk

from medsafe_hardware_emulator import (
    add_hardware_options,
    emulate_hardware,
    validate_hardware_options,
)


def lid_picture(position):
    surface = cairo.ImageSurface(cairo.FORMAT_ARGB32, 520, 250)
    ctx = cairo.Context(surface)
    ctx.set_source_rgb(0.07, 0.12, 0.17)
    ctx.paint()

    # Caja en corte lateral, con la bisagra fija en el lado izquierdo.
    ctx.set_source_rgb(0.14, 0.24, 0.32)
    ctx.rectangle(108, 164, 304, 57)
    ctx.fill()
    ctx.set_source_rgb(0.25, 0.40, 0.48)
    ctx.rectangle(108, 164, 304, 4)
    ctx.fill()

    ctx.save()
    ctx.translate(110, 159)
    ctx.rotate(-math.radians(27 * position / 100))
    ctx.set_line_width(13)
    ctx.set_line_cap(cairo.LINE_CAP_ROUND)
    ctx.set_source_rgb(0.40, 0.87, 0.76)
    ctx.move_to(0, 0)
    ctx.line_to(299, 0)
    ctx.stroke()
    ctx.restore()

    ctx.set_source_rgb(0.89, 0.96, 0.98)
    ctx.arc(110, 159, 8, 0, 2 * math.pi)
    ctx.fill()

    buffer = BytesIO()
    surface.write_to_png(buffer)
    return Gdk.Texture.new_from_bytes(GLib.Bytes.new(buffer.getvalue()))


class HardwareView:
    def __init__(self, hardware, interactive=False):
        self.hardware = hardware
        self.closed = False
        self.previous = None
        self.window = Gtk.Window(title="MedSafe · Hardware virtual")
        self.window.set_default_size(560, 580)
        self.window.connect("close-request", self.on_close)
        layout = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12)
        for side in ("top", "bottom", "start", "end"):
            getattr(layout, f"set_margin_{side}")(16)
        self.window.set_child(layout)

        title = Gtk.Label(xalign=0)
        title.set_markup("<span size='x-large' weight='bold'>Hardware virtual de MedSafe</span>")
        layout.append(title)
        self.picture = Gtk.Picture()
        self.picture.set_size_request(420, 200)
        self.picture.set_vexpand(True)
        layout.append(self.picture)

        self.state = Gtk.Label(xalign=0)
        layout.append(self.state)
        self.indicators = Gtk.Label(xalign=0, wrap=True)
        layout.append(self.indicators)

        sensor_grid = Gtk.Grid(column_spacing=12, row_spacing=6)
        layout.append(sensor_grid)
        self.sensor_scales = []
        sensors = (
            ("Temperatura (°C)", "temperatureC", -40, 125, 0.5),
            ("Luz interior (%)", "lightInsidePct", 0, 100, 1),
            ("Luz exterior (%)", "lightOutsidePct", 0, 100, 1),
        )
        for row, (label, key, lower, upper, step) in enumerate(sensors):
            text = Gtk.Label(label=label, xalign=0)
            scale = Gtk.Scale.new_with_range(Gtk.Orientation.HORIZONTAL, lower, upper, step)
            scale.set_hexpand(True)
            scale.set_draw_value(True)
            scale.set_value(hardware.snapshot[key])
            text.set_mnemonic_widget(scale)
            self.sensor_scales.append(scale)
            sensor_grid.attach(text, 0, row, 1, 1)
            sensor_grid.attach(scale, 1, row, 1, 1)
        for scale in self.sensor_scales:
            scale.connect("value-changed", self.sensors_changed)

        if interactive:
            actions = Gtk.Box(spacing=8)
            self.open_button = Gtk.Button(label="Abrir tapa")
            self.close_button = Gtk.Button(label="Cerrar tapa")
            self.open_button.connect("clicked", self.command, "open")
            self.close_button.connect("clicked", self.command, "close")
            actions.append(self.open_button)
            actions.append(self.close_button)
            layout.append(actions)
        else:
            self.open_button = self.close_button = None
            layout.append(Gtk.Label(label="Envía los comandos desde ThingsBoard.", xalign=0))

        self.refresh()
        self.window.present()

    def on_close(self, _window):
        self.closed = True
        return False

    def command(self, _button, action):
        self.hardware.step(action)
        self.refresh()

    def sensors_changed(self, _scale):
        self.hardware.set_sensors(*(scale.get_value() for scale in self.sensor_scales))
        self.refresh()

    def refresh(self):
        snapshot = self.hardware.snapshot
        if snapshot == self.previous:
            return
        position = snapshot["lidPositionPct"]
        if self.previous is None or position != self.previous["lidPositionPct"]:
            self.picture.set_paintable(lid_picture(position))
        state = snapshot["lidState"]
        self.state.set_markup(f"<b>{state}</b> · Recorrido virtual {position:.0f} %")
        indicators = (
            ("Final abierto", "openSwitch"), ("Final cerrado", "closedSwitch"),
            ("Alarma", "alarmActive"), ("Aviso de cierre", "warningActive"),
        )
        self.indicators.set_text("   ·   ".join(
            f"{label}: {'activo' if snapshot[key] else 'inactivo'}"
            for label, key in indicators
        ))
        if self.open_button is not None:
            self.open_button.set_sensitive(state == "CLOSED")
            self.close_button.set_sensitive(state == "OPEN")
        self.previous = snapshot

    def poll(self):
        context = GLib.MainContext.default()
        while context.pending():
            context.iteration(False)
        if not self.closed:
            self.refresh()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    add_hardware_options(parser)
    args = parser.parse_args()
    validate_hardware_options(parser, args)
    if not Gtk.init_check():
        parser.exit(1, "No se pudo abrir una sesión gráfica GTK.\n")
    with emulate_hardware(args) as hardware:
        view = HardwareView(hardware, interactive=True)
        loop = GLib.MainLoop()

        def tick():
            if view.closed:
                loop.quit()
                return GLib.SOURCE_REMOVE
            hardware.step()
            view.refresh()
            return GLib.SOURCE_CONTINUE

        GLib.timeout_add(40, tick)
        loop.run()
    return 0


if __name__ == "__main__":
    sys.exit(main())
