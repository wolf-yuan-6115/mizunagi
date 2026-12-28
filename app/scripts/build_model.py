"""Tessellate the case assembly into a GLB for the web app.

Reads case/Mizunagi_Case_Assembly.step and writes the path given as the first argument.
"""
import sys
from pathlib import Path

import cadquery as cq

# Linear RGB: resin shell, connectors, button caps.
COLORS = {"Case": (0.68, 0.67, 0.65), "PCB": (0.02, 0.02, 0.022), "Button": (0.2, 0.2, 0.21)}
CASE = Path(__file__).resolve().parents[2] / "case"

assembly = cq.Assembly.load(str(CASE / "Mizunagi_Case_Assembly.step"))
model = cq.Assembly(name="Mizunagi")
for part in assembly.children:
    if part.name == "Light_Guide":  # Hidden behind the lid. The app lights the lid itself.
        continue
    # The optimizer merges every part that shares a color into one mesh.
    kind = part.name.split("_")[0]
    model.add(part.obj, name=part.name, loc=part.loc, color=cq.Color(*COLORS[kind]))
model.export(sys.argv[1], tolerance=0.03, angularTolerance=0.25)
