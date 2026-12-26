"""Draw original-image inclusive bboxes from a validated formal report. No serial."""
import argparse,csv,hashlib,json,zlib
from pathlib import Path
from PIL import Image,ImageDraw,ImageFont
SCHEMA='pcb-inspection/0.7.0'
def _object(pairs):
 result={}
 for key,value in pairs:
  if key in result:raise ValueError('Duplicate report key: '+key)
  result[key]=value
 return result
def parse_report(raw,require_success=True):
 if not isinstance(raw,(bytes,str)) or not 0<len(raw)<=65536:raise ValueError('Report exceeds bounded V0.9 capacity')
 r=json.loads(raw,object_pairs_hook=_object,parse_constant=lambda s:(_ for _ in ()).throw(ValueError('Nonfinite report number')))
 if not isinstance(r,dict) or r.get('schema_version')!=SCHEMA or r.get('coordinate_system')!='original_pixels' or r.get('crop_offset')!=3 or r.get('algorithm')!='S5_64':raise ValueError('Unsupported report schema/coordinate system')
 integer=lambda n:type(n)is int
 if not integer(r.get('task_id')) or not 1<=r['task_id']<=0xffffffff:raise ValueError('Invalid task identity')
 image=r['image'];w,h=image['width'],image['height']
 if not(integer(w) and integer(h) and 7<=w<=640 and 7<=h<=640 and image['golden_address']==0x01000000 and image['test_address']==0x01100000):raise ValueError('Invalid image metadata')
 if not(integer(r['threshold']) and r['threshold']==32 and r['morphology']=='DILATION'):raise ValueError('Invalid processing configuration')
 if r.get('cleanup_pending') is not False or type(r.get('results_valid')) is not bool:raise ValueError('Report cleanup/validity incorrect')
 if r['status']!='SUCCESS':
  if r['status'] not in ['INVALID','OVERFLOW','DMA_ERROR'] or r['results_valid'] or r['defects']!=[] or r['defect_count'] is not None or r['error']['code']=='NONE':raise ValueError('Invalid failure report')
  if require_success:raise ValueError('Task failed; no valid candidates to draw')
  return r
 if not r['results_valid'] or r['error']['code']!='NONE' or r['error']['hardware_flags']!=0:raise ValueError('False success report')
 count=r['defect_count'];items=r['defects'];labels=set()
 if not(integer(count) and isinstance(items,list) and count==len(items) and 0<=count<=256):raise ValueError('Invalid candidate count')
 for d in items:
  keys=['label','x_min','y_min','x_max','y_max','area']
  if not all(integer(d[k]) for k in keys):raise ValueError('Noninteger candidate field')
  label,x0,y0,x1,y1,area=[d[k] for k in keys]
  if label in labels or not 1<=label<=65535 or not(3<=x0<=x1<=w-4 and 3<=y0<=y1<=h-4 and x1-x0>=5 and y1-y0>=5 and 64<=area<=(x1-x0+1)*(y1-y0+1)):raise ValueError('Invalid/duplicate candidate bbox, label or area')
  if d.get('centroid_x') is not None or d.get('centroid_y') is not None:raise ValueError('Unexpected hardware centroid')
  labels.add(label)
 return r
def verify_receipt(raw,receipt,test_image,source):
 r=parse_report(raw)
 if len(raw)!=receipt['bytes'] or f'{zlib.crc32(raw):08X}'!=receipt['crc32'] or hashlib.sha256(raw).hexdigest()!=receipt['sha256'] or r['task_id']!=receipt['task_id']:raise ValueError('Saved report length/CRC/identity differs from REPORT_READ receipt')
 if source=='REPORT_FROM_PCB8' and receipt.get('source')!='REPORT_FROM_PCB8':raise ValueError('A fixture receipt cannot be relabeled as a real PCB8 session')
 with Image.open(test_image) as image:
  if f'{zlib.crc32(image.convert("L").tobytes()):08X}'!=receipt['test_pixels_crc32']:raise ValueError('Test pixels differ from the original BEGIN binding')
 return True
def render(test_image,raw_report,output,provenance='DEMO_FROM_FIXTURE',zoom=8):
 if provenance not in ['DEMO_FROM_FIXTURE','REPORT_FROM_PCB8']:raise ValueError('Explicit provenance required')
 r=parse_report(raw_report);output=Path(output);output.mkdir(parents=True,exist_ok=False)
 with Image.open(test_image) as source:original=source.convert('RGB');size=source.size
 if size!=(r['image']['width'],r['image']['height']):raise ValueError('Test image dimensions differ from report')
 image=original.copy();draw=ImageDraw.Draw(image);font=ImageFont.load_default(size=8)
 rows=[]
 for i,d in enumerate(r['defects'],1):
  # PIL rectangle endpoints are inclusive, like the old hardware report.
  x0,y0,x1,y1=[d[k] for k in ['x_min','y_min','x_max','y_max']]
  draw.text((min(x0,max(0,size[0]-5)),max(0,y0-8)),str(i),fill=(255,220,0),font=font)
  draw.rectangle((x0,y0,x1,y1),outline=(255,0,0),width=1)
  rows.append({'candidate_index':i,**d,'rectangle_width':x1-x0+1,'rectangle_height':y1-y0+1})
 image.save(output/'candidates.png')
 if zoom>1:
  # Separate readable preview; primary candidates.png retains original dimensions.
  scaled=original.resize((size[0]*zoom,size[1]*zoom),Image.Resampling.NEAREST)
  top=28;legend=240;height=max(scaled.height+top,44+len(rows)*20)
  preview=Image.new('RGB',(scaled.width+legend,height),(248,248,248));preview.paste(scaled,(0,top));pen=ImageDraw.Draw(preview);font_large=ImageFont.load_default(size=12)
  pen.text((5,7),provenance+' / task '+str(r['task_id']),fill=(30,30,30),font=font_large)
  for item in rows:
   i=item['candidate_index'];x0,y0,x1,y1=[item[k] for k in ['x_min','y_min','x_max','y_max']]
   box=(x0*zoom,y0*zoom+top,(x1+1)*zoom-1,(y1+1)*zoom-1+top)
   pen.rectangle(box,outline=(255,0,0),width=2)
   pen.rectangle((box[0]+2,box[1]+2,box[0]+13,box[1]+16),fill=(255,255,225));pen.text((box[0]+3,box[1]+2),str(i),fill=(10,10,10),font=font_large)
   pen.text((scaled.width+8,top+4+(i-1)*20),f'{i}: ({x0},{y0})-({x1},{y1}) A={item["area"]} L={item["label"]}',fill=(30,30,30),font=font_large)
  if not rows:pen.text((scaled.width+8,top+4),'No candidates',fill=(30,30,30),font=font_large)
  preview.save(output/'preview_zoom.png')
 (output/'report.json').write_bytes(raw_report)
 (output/'candidates.json').write_text(json.dumps(rows,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
 fields=['candidate_index','label','x_min','y_min','x_max','y_max','rectangle_width','rectangle_height','area']
 with (output/'candidates.csv').open('w',encoding='utf-8-sig',newline='') as stream:
  writer=csv.DictWriter(stream,fieldnames=fields,extrasaction='ignore');writer.writeheader();writer.writerows(rows)
 summary={'source':provenance,'task_id':r['task_id'],'status':r['status'],'candidate_count':len(rows),'original_size':list(size),'output_size':list(image.size),'coordinates':'original inclusive; no extra crop offset','classification':'NONE; CCL labels are not defect classes'}
 (output/'summary.json').write_text(json.dumps(summary,ensure_ascii=False,indent=2)+'\n',encoding='utf-8');return summary
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--test',type=Path,required=True);p.add_argument('--report',type=Path,required=True);p.add_argument('--receipt',type=Path);p.add_argument('--output',type=Path,required=True);p.add_argument('--source',choices=['DEMO_FROM_FIXTURE','REPORT_FROM_PCB8'],required=True);a=p.parse_args()
 if a.source=='REPORT_FROM_PCB8' and not a.receipt:p.error('Formal saved-report rendering requires its REPORT_READ receipt')
 raw=a.report.read_bytes()
 if a.receipt:verify_receipt(raw,json.loads(a.receipt.read_text(encoding='utf-8')),a.test,a.source)
 print(json.dumps(render(a.test,raw,a.output,a.source),ensure_ascii=False))
