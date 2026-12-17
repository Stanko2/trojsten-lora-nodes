# Paint the enclosure and save preview PNGs. Needs the FreeCAD GUI (xvfb is enough):
#   xvfb-run -a freecad hardware/freecad/render_views.py
# Colors are written into the FCStd before parts are moved for the exploded shots.

import os

import FreeCAD as App
import FreeCADGui as Gui

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
FCSTD = os.path.join(ROOT, "hardware", "freecad", "lora_node_enclosure.FCStd")
OUT = os.path.join(ROOT, "hardware", "preview")
os.makedirs(OUT, exist_ok=True)

try:
    from PySide6 import QtCore
except ImportError:
    from PySide2 import QtCore

# Keep identical to COLORS in build_enclosure.py.
COLORS = {
    "FrontBody": (0.16, 0.38, 0.26),
    "BackCover": (0.62, 0.74, 0.34),
    "BatteryDoor": (0.88, 0.42, 0.12),
    "Ref_ESP32": (0.15, 0.38, 0.78),
    "Ref_USBC": (0.78, 0.80, 0.84),
    "Ref_JST": (0.93, 0.93, 0.90),
    "Ref_E22": (0.74, 0.16, 0.13),
    "Ref_E22Pins": (0.86, 0.68, 0.26),
    "Ref_ModuleSMA": (0.74, 0.56, 0.18),
    "Ref_Antenna": (0.10, 0.10, 0.11),
    "Ref_OLED": (0.15, 0.74, 0.80),
    "Ref_Cell": (0.18, 0.48, 0.64),
    "Ref_PlateBot": (0.80, 0.82, 0.85),
    "Ref_PlateTop": (0.86, 0.68, 0.26),
    "Ref_Screw_BL": (0.70, 0.72, 0.74),
    "Ref_Screw_TR": (0.70, 0.72, 0.74),
}

doc = App.openDocument(FCSTD)
Gui.showMainWindow()


def apply_colors():
    for obj in doc.Objects:
        rgb = COLORS.get(obj.Name)
        if rgb is None or obj.TypeId != "Part::Feature":
            continue
        view = obj.ViewObject
        view.ShapeColor = (rgb[0], rgb[1], rgb[2])
        view.Transparency = 0
        if hasattr(view, "LineColor"):
            view.LineColor = tuple(max(0.0, c * 0.35) for c in rgb)


def _view():
    Gui.updateGui()
    gui_doc = Gui.getDocument(doc.Name)
    Gui.setActiveDocument(doc.Name)
    return gui_doc.activeView()


def _shot(name, setup):
    view = _view()
    setup(view)
    Gui.updateGui()
    view.fitAll()
    Gui.updateGui()
    path = os.path.join(OUT, name)
    view.saveImage(path, 1400, 1000, "White")
    print("wrote", path)


def _set_cam(view, rot):
    view.setCameraOrientation(rot)


def _front_straight(view):
    """Straight-on view of the front display face (+Y), +Z up."""
    rot = App.Rotation(App.Vector(0, 0, 1), 180).multiply(App.Rotation(App.Vector(1, 0, 0), 90))
    _set_cam(view, rot)


def _front_iso(view):
    """Upright three-quarter view of the front display face (+Y)."""
    base = App.Rotation(App.Vector(0, 0, 1), 180).multiply(App.Rotation(App.Vector(1, 0, 0), 90))
    yaw = App.Rotation(App.Vector(0, 1, 0), 28)
    pitch = App.Rotation(App.Vector(1, 0, 0), -18)
    _set_cam(view, base.multiply(yaw).multiply(pitch))


def _back_straight(view):
    """Straight-on view of the back face (-Y), +Z up."""
    _set_cam(view, App.Rotation(App.Vector(1, 0, 0), 90))


def _back_iso(view):
    """Upright three-quarter view of the back face (-Y) with battery door and screws."""
    base = App.Rotation(App.Vector(1, 0, 0), 90)
    yaw = App.Rotation(App.Vector(0, 1, 0), -28)
    pitch = App.Rotation(App.Vector(1, 0, 0), -18)
    _set_cam(view, base.multiply(yaw).multiply(pitch))


def _top_straight(view):
    _set_cam(view, App.Rotation())


def _bottom_straight(view):
    _set_cam(view, App.Rotation(App.Vector(1, 0, 0), 180))


def shoot():
    try:
        apply_colors()
        doc.save()
        print("saved colors", FCSTD)

        _shot("closed_front_iso.png", _front_iso)
        _shot("closed_back_iso.png", _back_iso)
        _shot("closed_top.png", _top_straight)
        _shot("closed_bottom.png", _bottom_straight)

        # Explode from the back so the sliding door, cell cradle, both contact plates, and boards are clear.
        doc.getObject("BatteryDoor").Placement.Base.x -= 30
        doc.getObject("BatteryDoor").Placement.Base.z -= 28
        for name in ("BackCover", "Ref_Screw_BL", "Ref_Screw_TR"):
            obj = doc.getObject(name)
            obj.Placement.Base.x += 78
            obj.Placement.Base.y -= 14
        doc.getObject("Ref_Antenna").ViewObject.Visibility = False
        doc.recompute()

        _shot("exploded_back.png", _back_straight)
        _shot("exploded_iso.png", _back_iso)
    except Exception as exc:
        import traceback
        traceback.print_exc()
        print("RENDER FAILED", exc)
    os._exit(0)


QtCore.QTimer.singleShot(1200, shoot)
