import numpy as np, magpylib as magpy
from magpylib_force import getFT
def pull(d,h,Br,gap,mesh=(8,20,8)):
    a=magpy.magnet.Cylinder(dimension=(d/1000,h/1000),polarization=(0,0,Br),position=(0,0,0))
    b=magpy.magnet.Cylinder(dimension=(d/1000,h/1000),polarization=(0,0,Br),position=(0,0,(h+gap)/1000))
    b.meshing=2000
    F,T=getFT(a,b); return -F[2]   # attraction pulls b toward a (negative z)
for name,d,h,Br in [("4x2 N35",4,2,1.18),("4x2 N52",4,2,1.43),("6x2 N52",6,2,1.43),("6x3 N52",6,3,1.43),("8x2 N52",8,2,1.43)]:
    print(name, [round(pull(d,h,Br,g),2) for g in (1.6,2.0)], "N per pair at 1.6 / 2.0 mm gap")
