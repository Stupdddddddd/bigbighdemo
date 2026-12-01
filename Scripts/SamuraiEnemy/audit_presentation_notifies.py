"""Read saved original/full montage notify clocks; never save or modify an asset."""
import json
import os
import unreal

ROOT = '/Game/SamuraiEnemy/Boris'
report = {'status': 'complete', 'montages': []}
for name in ['HeavyClaw', 'HeavyClaw_Full', 'LeapSlam', 'LeapSlam_Full']:
    montage = unreal.load_asset(ROOT+'/Montages/AM_Boris_'+name)
    row = {'name': name, 'exists': montage is not None}
    if montage:
        row.update(path=montage.get_path_name(), length=float(montage.get_editor_property('sequence_length')),
            presentation_tag=unreal.EditorAssetLibrary.get_metadata_tag(montage, 'SamuraiBorisPresentation'), notifies=[])
        row['segments'] = [{'source': s.get_editor_property('anim_reference').get_path_name(),
            **{p: float(s.get_editor_property(p)) for p in ['start_pos','anim_start_time','anim_end_time','anim_play_rate']}}
            for tr in montage.get_editor_property('slot_anim_tracks')
            for s in tr.get_editor_property('anim_track').get_editor_property('anim_segments')]
        for event in unreal.AnimationLibrary.get_animation_notify_events(montage):
            state = event.get_editor_property('notify_state_class')
            item = {'class': state.get_class().get_name() if state else str(event.get_editor_property('notify_name')),
                'start': float(unreal.AnimationLibrary.get_anim_notify_event_trigger_time(event)),
                'duration': float(unreal.AnimationLibrary.get_anim_notify_event_duration(event))}
            for prop in ['trigger_time_offset','end_trigger_time_offset','duration','link_method','link_value','segment_index','segment_begin_time','segment_length']:
                try:
                    value = event.get_editor_property(prop)
                    item['raw_'+prop] = value if isinstance(value,(float,int,str,bool)) else str(value)
                except Exception:
                    item['raw_'+prop] = 'not exposed'
            if isinstance(state, unreal.SamuraiEnemyHitWindow):
                item.update(group=str(state.get_editor_property('hit_group')),socket=str(state.get_editor_property('socket_name')),
                    radius=float(state.get_editor_property('radius')),multiplier=float(state.get_editor_property('damage_multiplier')))
            row['notifies'].append(item)
    report['montages'].append(row)
output = os.path.join(unreal.Paths.project_saved_dir(),'CodexEnemy','presentation-notify-audit.json')
with open(output,'w',encoding='utf-8') as stream:
    json.dump(report,stream,indent=2)
unreal.log('PRESENTATION_NOTIFY_AUDIT_COMPLETE '+output)
