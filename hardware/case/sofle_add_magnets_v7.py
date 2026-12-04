# Sofle shells: 7 round 6.4 mm pockets for 6x2 mm N52 magnets, 0.8 mm outer skin, loaded from inside
import trimesh, numpy as np, manifold3d as m
s=trimesh.load('../in/sofle_right.stl')
S=m.Manifold(m.Mesh(vert_properties=np.asarray(s.vertices,np.float32),tri_verts=np.asarray(s.faces,np.uint32)))
MAGS=[(11.0,4.8),(21.5,4.8),(32.0,4.8),(42.5,4.8),(53.0,4.8),(63.0,9.1),(73.0,9.1)]
R, WALL_OUT, SKIN, FLOOR_TOP = 3.2, -4.5, 0.8, -0.9
cut=None
for xm,zm in MAGS:
    y, z = xm-76.69, zm-6.6
    c = m.Manifold.cylinder(-0.5-(WALL_OUT+SKIN)+0.05, R, R, 96).rotate([0,90,0]).translate([WALL_OUT+SKIN, y, z])
    if z - R < FLOOR_TOP:   # pocket dips below the floor top: add a flat-bottomed drop-in trough on the inside
        c = c + m.Manifold.cube([2.3, 2*R, FLOOR_TOP+0.2-(z-R)]).translate([-0.55, y-R, z-R])
    cut = c if cut is None else cut + c
out = S - cut
for name, M in (('right', out), ('left', out.mirror([1,0,0]))):
    mm = M.to_mesh(); t = trimesh.Trimesh(mm.vert_properties[:,:3], mm.tri_verts)
    t.export(f'../out/sofle_{name}_v7_magnets.stl'); print(name, t.is_watertight, round(t.volume,1), t.bounds.round(2).tolist())
# checks: skin intact, nothing visible from outside / below
def box(x0,x1,y0,y1,z0,z1): return m.Manifold.cube([x1-x0,y1-y0,z1-z0]).translate([x0,y0,z0])
for xm,zm in MAGS:
    y,z=xm-76.69,zm-6.6
    sk=m.Manifold.cylinder(SKIN,R+0.3,R+0.3,64).rotate([0,90,0]).translate([WALL_OUT,y,z])
    under=box(-0.55,1.75,y-R,y+R,-6.6,z-R)
    print(xm,'skin',round((sk^out).volume()/(sk^S).volume(),4),'floor under trough',round((under^out).volume()/under.volume(),3) if z-R<FLOOR_TOP else '-')
print('removed', round(S.volume()-out.volume(),1))
