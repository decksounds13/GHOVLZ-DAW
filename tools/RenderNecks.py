"""Generate the 24-fret studio neck atlases. Run Blender in background with --factory-startup --python this_file -- output_folder."""
import bpy, math, sys, os, pathlib
from mathutils import Vector
from math import pi
dst=pathlib.Path(sys.argv[sys.argv.index('--')+1]).resolve()
dst.mkdir(exist_ok=True,parents=True)
bpy.ops.wm.read_factory_settings(use_empty=True)
scene=bpy.context.scene
scene.render.engine='CYCLES'
scene.cycles.device='CPU'
scene.cycles.samples=6
scene.cycles.use_denoising=True
scene.render.threads_mode='FIXED'
scene.render.threads=max(2,min(8, (os.cpu_count() or 6)-3))
scene.render.resolution_x=2400
scene.render.resolution_y=3024
scene.render.resolution_percentage=100
scene.render.image_settings.file_format='PNG'
scene.render.image_settings.color_mode='RGBA'
scene.render.film_transparent=True
scene.render.image_settings.color_depth='8'
scene.render.use_persistent_data=True
scene.view_settings.view_transform='AgX'
scene.view_settings.look='AgX - Medium High Contrast'
world=bpy.data.worlds.new('Softbox studio')
scene.world=world;world.use_nodes=True
world.node_tree.nodes['Background'].inputs['Color'].default_value=(.27,.32,.41,1)
world.node_tree.nodes['Background'].inputs['Strength'].default_value=.55
def mat(name,color,metal=0,rough=.45):
 m=bpy.data.materials.new(name);m.use_nodes=True
 p=m.node_tree.nodes.get('Principled BSDF')
 p.inputs['Base Color'].default_value=(*color,1)
 p.inputs['Metallic'].default_value=metal
 p.inputs['Roughness'].default_value=rough
 return m
def texture(m,scale,dist,colors):
 nd=m.node_tree.nodes;link=m.node_tree.links.new;p=nd.get('Principled BSDF')
 t=nd.new('ShaderNodeTexCoord'); t.location=(-1000,0)
 mult=nd.new('ShaderNodeVectorMath'); mult.operation='MULTIPLY';mult.inputs[1].default_value=scale;mult.location=(-800,0)
 link(t.outputs['Object'],mult.inputs[0])
 n=nd.new('ShaderNodeTexNoise');n.inputs['Scale'].default_value=1;n.inputs['Detail'].default_value=4;n.inputs['Roughness'].default_value=.67;n.inputs['Distortion'].default_value=dist;n.location=(-560,0)
 link(mult.outputs[0],n.inputs['Vector'])
 r=nd.new('ShaderNodeValToRGB');r.location=(-310,100)
 ramp=r.color_ramp;ramp.elements[0].position=.24;ramp.elements[1].position=.76
 mid=ramp.elements.new(.51)
 for e,c in zip(ramp.elements,colors): e.color=(*c,1)
 link(n.outputs['Fac'],r.inputs[0]);link(r.outputs[0],p.inputs['Base Color'])
 bump=nd.new('ShaderNodeBump');bump.location=(-280,-220)
 bump.inputs['Strength'].default_value=.22;bump.inputs['Distance'].default_value=.15
 link(n.outputs['Fac'],bump.inputs['Height']);link(bump.outputs['Normal'],p.inputs['Normal'])
 return ramp
wood=mat('Quarter sawn fingerboard',(.14,.055,.021),.03,.44)
colors=[[(.02,.006,.003),(.117,.036,.014),(.34,.146,.059)],[(.18,.063,.013),(.47,.245,.078),(.82,.58,.25)],[(.005,.004,.004),(.026,.022,.019),(.092,.073,.052)]]
ramp=texture(wood,(.011,.46,.6),.22,colors[0])
fret=mat('Dressed nickel silver',(.66,.64,.59),.94,.23)
ivory=mat('Bone',(.8,.70,.51),0,.32)
edge=mat('Ivoroid binding',(.5,.375,.217),.05,.31)
steel=mat('Plain steel',(.68,.685,.7),.96,.2)
wrap=mat('Nickel round wound',(.39,.43,.46),.86,.37)
wt=wrap.node_tree
tex=wt.nodes.new('ShaderNodeTexCoord');wave=wt.nodes.new('ShaderNodeTexWave')
wave.inputs['Scale'].default_value=.65;wave.inputs['Distortion'].default_value=.03
wt.links.new(tex.outputs['Object'],wave.inputs['Vector'])
bump=wt.nodes.new('ShaderNodeBump');bump.inputs['Strength'].default_value=.62;bump.inputs['Distance'].default_value=.16
wt.links.new(wave.outputs[0],bump.inputs['Height']);wt.links.new(bump.outputs['Normal'],wt.nodes.get('Principled BSDF').inputs['Normal'])
pearl=mat('Pearloid inlay',(.72,.76,.69),.19,.24)
texture(pearl,(.34,.32,.37),.74,[(.19,.24,.22),(.62,.66,.58),(.93,.85,.7)])
black=mat('Black phenolic',(.009,.007,.005),.03,.4)
def item(o,name,m,smooth=False):
 o.name=name;o.data.materials.append(m)
 if smooth:
  for p in o.data.polygons:p.use_smooth=True
 return o
def rod(name,start,end,radius,m,flatten=1.):
 a,b=Vector(start),Vector(end);v=b-a
 bpy.ops.mesh.primitive_cylinder_add(vertices=24,radius=radius,depth=v.length,location=(a+b)/2)
 obj=item(bpy.context.object,name,m,True);obj.rotation_euler=v.to_track_quat('Z','Y').to_euler();obj.scale.x*=flatten
 for f in obj.data.polygons:
  if len(f.vertices)>4:f.use_smooth=False
 return obj
def plank(name,x0,x1,lo,hi,z0,z1,m,bevel):
 pts=[(x,y,z) for z in (z0,z1) for x,y in ((x0,lo[0]),(x1,lo[1]),(x1,hi[1]),(x0,hi[0]))]
 mesh=bpy.data.meshes.new(name);mesh.from_pydata(pts,[],[(3,2,1,0),(4,5,6,7),(0,1,5,4),(1,2,6,5),(2,3,7,6),(3,0,4,7)])
 obj=bpy.data.objects.new(name,mesh);collection.objects.link(obj);item(obj,name,m)
 b=obj.modifiers.new('Rolled edge','BEVEL');b.width=bevel;b.segments=4
 obj.modifiers.new('Plane normals','WEIGHTED_NORMAL')
 return obj
def pos(i):return 640*(1-2**(-i/12))
markers=[]
for row,(cnt,w,gain) in enumerate([(6,44,11),(7,51,11),(8,58,11),(4,40,15),(5,47,16),(6,55,17),(7,63,18)]):
 name=('Guitar ' if row<3 else 'Bass ')+str(cnt)
 collection=bpy.data.collections.new(name);scene.collection.children.link(collection)
 bpy.context.view_layer.active_layer_collection=bpy.context.view_layer.layer_collection.children[name]
 y=270-90*row
 def width(x):return w+gain*x/480
 def rim(side,inset=0):return [y+side*(width(x)/2-inset) for x in (-10,490)]
 plank('Binding',-10,490,rim(-1),rim(1),-8,-.24,edge,.57)
 plank('Fretboard',-10,490,rim(-1,1.05),rim(1,1.05),-1,0,wood,.23)
 plank('Nut',-4.8,0,[y-w/2]*2,[y+w/2]*2,-.6,1.68,ivory,.38)
 for i in range(1,25):
  x=pos(i);h=width(x)/2-.83
  rod('Crown %02d'%i,(x,y-h,.08),(x,y+h,.08),1.12 if row<3 else 1.32,fret)
  if i in (3,5,7,9,12,15,17,19,21,24):
   xx=.5*(x+pos(i-1))
   for j in ([-.246,.246] if i in [12,24] else [0]):
    cy=y+width(xx)*j
    markers.append(rod('Inlay',(xx,cy,-.42),(xx,cy,.015),3.06 if row<3 else 3.62,pearl))
 for s in range(cnt):
  def yy(x):return y+(s/(cnt-1)-.5)*(width(x)-8)
  gauge=([48,38,28,18,14,10],[60,46,36,26,17,13,10],[76,60,46,36,26,17,13,10],[105,85,65,45],[130,105,85,65,45],[130,105,85,65,45,32],[154,130,105,85,65,45,32])[row][s]
  radius=.0127*gauge
  rod('String %d | .%03d'%(cnt-s,gauge),(-11,yy(-11),1.56+radius),(491,yy(491),2.9+radius),radius,wrap if gauge>20 else steel)
bpy.context.view_layer.active_layer_collection=bpy.context.view_layer.layer_collection
bpy.ops.object.camera_add(location=(240,0,820))
cam=bpy.context.object;cam.data.type='ORTHO';cam.data.ortho_scale=630;cam.data.clip_end=2500;scene.camera=cam
def soft(name,where,energy,width,height,color):
 light=bpy.data.lights.new(name,'AREA');light.shape='RECTANGLE';light.size=width;light.size_y=height
 light.color=color;light.energy=energy
 obj=bpy.data.objects.new(name,light);scene.collection.objects.link(obj);obj.location=where
 obj.rotation_euler=(Vector((240,0,0))-obj.location).to_track_quat('-Z','Y').to_euler()
soft('Long warm key',(166,345,432),2920000,830,170,(1,.87,.74))
soft('Cool strip',(240,-366,315),1660000,790,83,(.7,.84,1))
soft('Crown glint',(-161,-64,235),1610000,84,890,(1,.97,.89))
soft('Return edge',(595,44,242),1200000,60,800,(.9,.94,1))
for i,style in enumerate(['Rosewood','Maple','Ebony']):
 for elem,c in zip(ramp.elements,colors[i]):elem.color=(*c,1)
 for o in markers:o.data.materials[0]=black if i==1 else pearl
 scene.render.filepath=str(dst/('Necks-'+style+'.png'))
 if i==0:
  bpy.ops.wm.save_as_mainfile(filepath=str(dst.parent/'GHOVLZ - Studio Necks.blend'),compress=True)
 bpy.ops.render.render(write_still=True)
 print('FINISHED',style,flush=True)

