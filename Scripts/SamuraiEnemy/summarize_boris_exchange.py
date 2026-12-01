"""Read completed reports and assemble local evidence; uses ordinary Python, no Unreal edits."""
import hashlib,json,math,shutil,sys
from pathlib import Path
root=Path(__file__).resolve().parents[2];out=root/'Saved/CodexEnemy';screens=root/'Docs/Screenshots'
reports={}
paths=[out/f'enemy-validation-{fps}.json' for fps in (30,60,120)]
paths += [root/f'Saved/CodexCombat/guard-validation-{fps}.json' for fps in (30,60,120)]
paths += [out/'boris-moving-combo.json']
paths += [out/f'boris-exchange-slam-{case}.json' for case in ('damage','block','tap','precision')]
for path in paths:
    report=json.loads(path.read_text(encoding='utf-8-sig'))
    assert report.get('failures')==0 and report.get('status','passed')=='passed' and report.get('completed',True),path
    reports[path.stem]={'checks':len(report['checks']),'failures':0,'path':str(path),'sha256':hashlib.sha256(path.read_bytes()).hexdigest()}
damage=json.loads((out/'boris-exchange-slam-damage.json').read_text());rows=damage['rows']
origin=next(r['player'] for r in rows if r['contacts'])
metrics={'slam_horizontal_cm':max(math.dist(r['player'][:2],origin[:2]) for r in rows),
         'slam_height_cm':max(r['player'][2] for r in rows)-rows[0]['player'][2],
         'ground_camera_peak_cm':max(r['camera_offset'] for r in rows)}
combo=json.loads((out/'boris-moving-combo.json').read_text())
metrics['moving_combo_contacts']=max(r['contacts'] for r in combo['rows'])
metrics['moving_combo_travel_cm']=max(math.dist(r['enemy'][:2],combo['rows'][0]['enemy'][:2]) for r in combo['rows'])
for check in damage['checks']:
    if 'source' in check:metrics['fist_contact_source_seconds']=check['source']
for check in json.loads((out/'boris-exchange-slam-block.json').read_text())['checks']:
    if 'retreat_cm' in check:metrics['block_retreat_cm']=check['retreat_cm']
shots=[]
for report,prefix,labels in [(combo,'Combo',['Advance','Close','Recovery']),(damage,'Slam',['Landing','Air','Down'])]:
    for label in labels:
        shot=next(c for c in report['captures'] if c['label']==label)
        dest=screens/f'BorisExchange_{prefix}_{label}.png';screens.mkdir(exist_ok=True)
        shutil.copy2(shot['file'],dest);shots.append((prefix+' '+label,dest))
sys.path.insert(0,str(out/'ReviewTools'))
from PIL import Image,ImageDraw
canvas=Image.new('RGB',(1440,960),'#10191f');draw=ImageDraw.Draw(canvas)
for i,(label,path) in enumerate(shots):
    image=Image.open(path).convert('RGB');image.thumbnail((710,420))
    x=(i%2)*720+(720-image.width)//2;y=(i//2)*320+30
    image.thumbnail((710,280));canvas.paste(image,(x,y));draw.text(((i%2)*720+12,(i//2)*320+8),label,fill='white')
review=screens/'BorisExchange_Results.jpg';canvas.save(review,quality=90)
assets=['Content/SamuraiEnemy/Boris/DA_BorisEnemy.uasset','Content/SamuraiEnemy/Boris/DA_Boris_MarchingFlurry.uasset',
        'Content/SamuraiEnemy/Boris/Montages/AM_Boris_MarchingFlurry.uasset','Content/SamuraiEnemy/Boris/RootMotion/AS_Boris_MarchingFlurry.uasset',
        'Content/SamuraiEnemy/Boris/DA_Boris_Pounce.uasset','Content/SamuraiEnemy/Boris/RootMotion/AS_Boris_Pounce_Long_RM.uasset',
        'Content/SamuraiEnemy/Boris/Montages/AM_Boris_Pounce.uasset','Content/SamuraiEnemy/Boris/DA_Boris_LeapSlam.uasset',
        'Content/SamuraiEnemy/Boris/Montages/AM_Boris_UltimateSlam.uasset','Content/SamuraiCombat/DA_SamuraiCombatConfig.uasset']
summary={'status':'passed','total_checks':sum(r['checks'] for r in reports.values()),'reports':reports,'metrics':metrics,
    'dll_sha256':hashlib.sha256((root/'Binaries/Win64/UnrealEditor-bigbighdemo.dll').read_bytes()).hexdigest(),
    'assets':{p:hashlib.sha256((root/p).read_bytes()).hexdigest() for p in assets},'review_image':str(review),
    'scope':'Single-player Development Editor. Root/contact suite at 30/60/120 rerun after air-braking adjustment; guard 30/60/120 rerun after buffered repeat-precision input adjustment. Moving/defense visual reports predate these isolated player recovery changes. Captures inspect appearance, not frame performance.'}
(out/'boris-exchange-summary.json').write_text(json.dumps(summary,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps({'checks':summary['total_checks'],'metrics':metrics,'review':str(review)},ensure_ascii=False))
