# Mizunagi firmware and web app for the USB-C headphone DAC
# Copyright (C) 2026 Wolf Yuan (me at wolf-yuan.dev)
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU Affero General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU Affero General Public License for more details.
#
# You should have received a copy of the GNU Affero General Public License
# along with this program.  If not, see <https://www.gnu.org/licenses/>.

"""Tessellate the case assembly into a GLB for the web app.

Reads case/Mizunagi_Case_Assembly.step and writes the path given as the first argument.
"""
import sys
from pathlib import Path

import cadquery as cq

# Linear RGB: resin shell, connectors, button caps.
COLORS = {"Case": (0.70, 0.73, 0.74), "PCB": (0.02, 0.02, 0.022), "Button": (0.2, 0.2, 0.21)}
CASE = Path(__file__).resolve().parents[2] / "case"

assembly = cq.Assembly.load(str(CASE / "Mizunagi_Case_Assembly.step"))
model = cq.Assembly(name="Mizunagi")
for part in assembly.children:
    if part.name == "Light_Guide":  # Hidden behind the lid. The app lights the lid itself.
        continue
    # The optimizer merges every part that shares a color into one mesh.
    red, green, blue = COLORS[part.name.split("_")[0]]
    if part.name == "Case_Top":  # The app fades the lid, so a tiny difference keeps it a mesh of its own.
        blue += 0.001
    model.add(part.obj, name=part.name, loc=part.loc, color=cq.Color(red, green, blue))
model.export(sys.argv[1], tolerance=0.03, angularTolerance=0.25)
