"""Summarize final-build regressions separately from earlier visual/feature checks."""
import hashlib,json
from pathlib import Path
root=Path(__file__).resolve().parents[2];saved=root/'Saved/CodexEnemy'
dll=root/'Binaries/Win64/UnrealEditor-bigbighdemo.dll'
def sha(path):return hashlib.sha256(path.read_bytes()).hexdigest()
def read(relative,final=True):
    path=root/relative;obj=json.loads(path.read_text(encoding='utf-8-sig'))
    assert obj.get('status','passed')=='passed' and obj.get('completed',True) and obj['failures']==0,relative
    assert all(c.get('passed',c.get('pass',False)) for c in obj['checks']),relative
    if final:assert path.stat().st_mtime>=dll.stat().st_mtime,relative
    return {'path':str(path),'checks':len(obj['checks']),'sha256':sha(path),'after_final_dll':path.stat().st_mtime>=dll.stat().st_mtime}
final=[read(p) for p in ['Saved/CodexEnemy/enemy-validation-60.json','Saved/CodexEnemy/boris-balance-validation-30.json','Saved/CodexEnemy/player-impact-validation.json']]
prior=[read(p,False) for p in ['Saved/CodexEnemy/balance-full-60.json','Saved/CodexEnemy/boris-combo-deflection-tap-60.json','Saved/CodexEnemy/boris-combo-deflection-precision-60.json','Saved/CodexEnemy/boris-combo-deflection-cancel-60.json','Saved/CodexCombat/guard-validation-60.json']]
migration=json.loads((saved/'boris-balance-tuning.json').read_text(encoding='utf-8'))
assert migration['status']=='complete' and migration['health']==1500 and migration['ground_fist_radius_cm']==20
report={'status':'passed','final_dll':{'path':str(dll),'sha256':sha(dll)},'final_checks':sum(r['checks'] for r in final),'final_failures':0,
        'final_reports':final,'earlier_feature_checks':prior,'tuning':migration,
        'notes':'Earlier full 60 Hz and combo/guard fixtures preceded the final skill-during-paralysis protection and 20 cm fist contact correction. Final native and 30 Hz PIE cover those corrections; final audio PIE covers recoil input protection.'}
(saved/'boris-balance-summary.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
print('Final-build checks:',report['final_checks'],'failures:',report['final_failures'])
