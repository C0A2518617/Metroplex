from pathlib import Path
import itertools, json, argparse
import numpy as np
parser=argparse.ArgumentParser(description='Candidate-only coplanar box audit; 9 local exposure samples are not a visibility proof.')
parser.add_argument('--asset-root', type=Path, required=True)
parser.add_argument('--output', type=Path, required=True)
args=parser.parse_args()
root=args.asset_root.resolve(); slots={28:'metroplex-tower',29:'aurora-corporate',34:'civic-step-offices',35:'gateway-twin-offices',47:'station-side-offices',48:'business-street-slab',72:'business-garden-court',77:'aster-blade-offices',78:'nami-crown-offices',79:'mirai-exchange'}
all_results={}
for slot,name in slots.items():
 lines=(root/'projects/buildings'/f'{name}.massetproj').read_text().splitlines(); boxes=[];materials=[]
 for line in lines:
  cols=line.split('\t')
  if len(cols)==3 and not cols[0].isdigit():
   nums=cols[2].split()
   if len(nums)>=7:
    try:materials.append(float(nums[6]))
    except ValueError:pass
  if len(cols)!=4 or not cols[0].isdigit() or cols[1]!='0':continue
  ns=list(map(float,cols[3].split()));pos=np.array(ns[:3]);rot=ns[3:6];dim=np.array(ns[6:9]);count=list(map(int,ns[15:18]));spacing=np.array(ns[18:21]);mats=list(map(int,ns[9:15]));opaque=all(materials[i]>.999 for i in mats) if materials else True
  if any(abs(rot[k])>.001 for k in (0,2)) or abs(rot[1]/90-round(rot[1]/90))>.00001:continue
  if round(rot[1]/90)%2:dim=dim[[2,1,0]]
  for off in itertools.product(*(range(k) for k in count)):
   center=pos+np.array(off)*spacing;boxes.append((cols[2],center-dim/2,center+dim/2,opaque))
 lo=np.array([x[1] for x in boxes]);hi=np.array([x[2] for x in boxes]);opaque=np.array([x[3] for x in boxes]); groups={}
 for axis in range(3):
  u,v=(axis+1)%3,(axis+2)%3
  for sign in (-1,1):
   coords=lo[:,axis] if sign<0 else hi[:,axis];order=np.argsort(coords)
   for ia,i in enumerate(order):
    for j in order[ia+1:]:
     if coords[j]-coords[i]>.0001:break
     l=np.maximum(lo[i],lo[j]);h=np.minimum(hi[i],hi[j]);du=h[u]-l[u];dv=h[v]-l[v]
     if du<=.0001 or dv<=.0001:continue
     samples=[]
     for fu,fv in itertools.product((.15,.5,.85),repeat=2):
      p=(l+h)/2;p[axis]=coords[i]+sign*.002;p[u]=l[u]+fu*du;p[v]=l[v]+fv*dv
      cover=np.all(p>lo+.00001,axis=1)&np.all(p<hi-.00001,axis=1)&opaque
      cover[i]=False;cover[j]=False
      samples.append(not np.any(cover))
     if not any(samples):continue
     key=(tuple(sorted((boxes[i][0],boxes[j][0]))),axis,sign)
     if key not in groups:groups[key]={'names':key[0],'axis':axis,'sign':sign,'count':0,'max_area':0,'sample':None}
     r=groups[key];r['count']+=1
     if du*dv>r['max_area']:r['max_area']=float(du*dv);r['sample']={'plane':float(coords[i]),'overlap_lo':l.tolist(),'overlap_hi':h.tolist(),'exposed_samples':sum(samples)}
 results=sorted(groups.values(),key=lambda x:-x['max_area']);all_results[slot]={'expanded_boxes':len(boxes),'candidates':results}
 print(slot,'boxes',len(boxes),'groups',len(results),flush=True)
 for r in results[:10]:print(' ',round(r['max_area'],3),r['count'],r['axis'],r['sign'],r['names'],flush=True)
args.output.write_text(json.dumps({'scope':'Axis-aligned or quarter-turn procedural boxes, all array instances; same outward normal, plane tolerance 0.1mm, positive-area rectangle overlap. Nine samples 2mm outside each overlapping face exclude locally occluded contacts; not a full-ray visibility or whole-triangle intersection proof. Coordinates Y-up. Production terrain foundation is not part of editable documents.', 'buildings':all_results},indent=2))
