import pcbnew as p
from pathlib import Path

board = p.BOARD()
board.SetCopperLayerCount(2)

def point(x, y):
    return p.VECTOR2I(p.FromMM(x), p.FromMM(y))

edge = p.PCB_SHAPE(board)
edge.SetShape(p.SHAPE_T_RECT)
edge.SetStart(point(50, 50))
edge.SetEnd(point(90, 70))
edge.SetLayer(p.Edge_Cuts)
edge.SetWidth(p.FromMM(0.1))
board.Add(edge)

signal = p.NETINFO_ITEM(board, "AUTO_ROUTE")
block = p.NETINFO_ITEM(board, "BLOCK")
board.Add(signal)
board.Add(block)

def pad(reference, x, y, net):
    footprint = p.FOOTPRINT(board)
    footprint.SetReference(reference)
    footprint.SetValue("TestPad")
    footprint.SetPosition(point(x, y))
    footprint.Reference().SetPosition(point(x, y - 2.5))
    footprint.Value().SetPosition(point(x, y + 2.5))
    footprint.SetLayer(p.F_Cu)
    footprint.SetAttributes(p.FP_SMD)
    copper = p.PAD(footprint)
    copper.SetNumber("1")
    copper.SetAttribute(p.PAD_ATTRIB_SMD)
    copper.SetShape(p.PAD_SHAPE_CIRCLE)
    copper.SetSize(point(1.5, 1.5))
    copper.SetPosition(point(x, y))
    layers = p.LSET()
    layers.AddLayer(p.F_Cu)
    layers.AddLayer(p.F_Mask)
    copper.SetLayerSet(layers)
    copper.SetNet(net)
    footprint.Add(copper)
    board.Add(footprint)

pad("TP1", 55, 60, signal)
pad("TP2", 85, 60, signal)
pad("TP3", 70, 60, block)

target = Path(__file__).with_name("autoroute_validation.kicad_pcb")
assert p.SaveBoard(str(target), board)
print(target)
