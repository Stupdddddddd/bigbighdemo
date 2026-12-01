"""Read-only source pose audit for the requested Ultimate_LSA slam."""
import json
from pathlib import Path
import unreal

base = '/Game/ParagonBoris/Characters/Heroes/Boris'
clip = unreal.load_asset(base+'/Animations/Ultimate_LSA')
options = unreal.AnimPoseEvaluationOptions()
options.set_editor_property('optional_skeletal_mesh', unreal.load_asset(base+'/Meshes/Boris'))
options.set_editor_property('evaluation_type', unreal.AnimDataEvalType.SOURCE)
options.set_editor_property('should_retarget', False)
options.set_editor_property('extract_root_motion', False)
options.set_editor_property('incorporate_root_motion_into_pose', True)
length = float(clip.get_editor_property('sequence_length'))
rows=[]
for i in range(round(length*30)+1):
    t=min(length,i/30)
    pose=unreal.AnimPoseExtensions.get_anim_pose_at_time(clip,t,options)
    bones={}
    for bone in ['root','pelvis','spine_03','head','hand_l','hand_r','foot_l','foot_r']:
        v=unreal.AnimPoseExtensions.get_bone_pose(pose,bone,unreal.AnimPoseSpaces.WORLD).translation
        bones[bone]=[v.x,v.y,v.z]
    rows.append(dict(time=t,bones=bones))
path=Path(unreal.Paths.project_saved_dir())/'CodexEnemy/boris-ultimate-source.json'
path.write_text(json.dumps(dict(path=clip.get_path_name(),length=length,rows=rows),indent=2),encoding='utf-8')
unreal.log('ULTIMATE_SOURCE_AUDIT '+str(path))
