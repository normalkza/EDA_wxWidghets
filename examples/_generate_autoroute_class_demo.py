"""Generate a classroom PCB exercise with KiCad's pcbnew Python API."""

from pathlib import Path
import pcbnew as pcb


def at(x, y):
    return pcb.VECTOR2I(pcb.FromMM(x), pcb.FromMM(y))


board = pcb.BOARD()
board.SetCopperLayerCount(2)

outline = pcb.PCB_SHAPE(board)
outline.SetShape(pcb.SHAPE_T_RECT)
outline.SetStart(at(50, 50))
outline.SetEnd(at(150, 125))
outline.SetLayer(pcb.Edge_Cuts)
outline.SetWidth(pcb.FromMM(0.1))
board.Add(outline)

nets = {}
for name in ("POWER", "CONTROL", "DATA", "STATUS", "CLOCK"):
    net = pcb.NETINFO_ITEM(board, name)
    board.Add(net)
    nets[name] = net


def test_pad(ref, x, y, net_name):
    footprint = pcb.FOOTPRINT(board)
    footprint.SetReference(ref)
    footprint.SetValue(net_name or "Obstacle")
    footprint.SetPosition(at(x, y))
    footprint.Reference().SetPosition(at(x, y - 4.5))
    footprint.Value().SetVisible(False)
    footprint.SetLayer(pcb.F_Cu)
    footprint.SetAttributes(pcb.FP_SMD)

    pad = pcb.PAD(footprint)
    pad.SetNumber("1")
    pad.SetAttribute(pcb.PAD_ATTRIB_SMD)
    pad.SetShape(pcb.PAD_SHAPE_CIRCLE)
    pad.SetSize(at(1.6, 1.6))
    pad.SetPosition(at(x, y))
    layers = pcb.LSET()
    layers.AddLayer(pcb.F_Cu)
    layers.AddLayer(pcb.F_Mask)
    pad.SetLayerSet(layers)
    if net_name:
        pad.SetNet(nets[net_name])
    footprint.Add(pad)
    board.Add(footprint)


routes = {
    "POWER": [(58, 60), (83, 60), (114, 60), (142, 60)],
    "CONTROL": [(58, 75), (88, 75), (116, 75), (142, 75)],
    "DATA": [(58, 90), (96, 90), (142, 90)],
    "STATUS": [(58, 105), (94, 105), (142, 105)],
    "CLOCK": [(58, 117), (142, 117)],
}
blockers = [
    (70, 60), (99, 60), (128, 60),
    (72, 75), (103, 75), (129, 75),
    (76, 90), (118, 90),
    (75, 105), (118, 105),
    (80, 117), (108, 117), (128, 117),
]

index = 1
for net_name, positions in routes.items():
    for x, y in positions:
        test_pad(f"TP{index}", x, y, net_name)
        index += 1
for x, y in blockers:
    test_pad(f"TP{index}", x, y, None)
    index += 1

target = Path(__file__).with_name("autoroute_class_demo.kicad_pcb")
assert pcb.SaveBoard(str(target), board)
print(target)
