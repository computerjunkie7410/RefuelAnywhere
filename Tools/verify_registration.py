import unreal

assert unreal.BlueprintAssetHelperLibrary.find_plugin_name_by_object_path('/Script/RefuelAnywhere.RefuelAnywhereSubsystem') == 'RefuelAnywhere'

module = unreal.get_default_object(unreal.RefuelAnywhereGameInstanceModule)
hooks = module.get_editor_property('widget_blueprint_hooks')
assert len(hooks) == 2
hook = hooks[0]
assert str(hook.get_editor_property('parent_widget_name')) == 'mRemoveButton'
assert 'mRemoveButton' in hook.get_parent_widget_names()
assert 'BPW_VehiclePath_ListItem' in str(hook.get_editor_property('widget_class'))
assert hook.get_editor_property('new_widget_class') == unreal.RefuelAnywhereWidget.static_class()
assert hook.get_editor_property('slot_configuration') is None

header = hooks[1]
assert str(header.get_editor_property('parent_widget_name')) == 'mCurrentTimeTable'
assert 'mCurrentTimeTable' in header.get_parent_widget_names()
assert header.get_editor_property('new_widget_class') == unreal.RefuelAnywhereHeaderWidget.static_class()
assert header.get_editor_property('slot_configuration').get_class().get_path_name() == '/Script/RefuelAnywhere.RefuelAnywhereHeaderSlot'

assert module.get_editor_property('root_module')
assert unreal.RefuelAnywhereRemoteCallObject.static_class() in module.get_editor_property('remote_call_objects')

world = unreal.get_default_object(unreal.RefuelAnywhereGameWorldModule)
assert world.get_editor_property('root_module')
assert unreal.RefuelAnywhereSubsystem.static_class() in world.get_editor_property('mod_subsystems')

state = unreal.get_default_object(unreal.RefuelAnywhereSubsystem)
assert state.get_editor_property('replication_policy') == unreal.SubsystemReplicationPolicy.SPAWN_ON_SERVER_REPLICATE
unreal.log('RefuelAnywhere SML registration and UI targets verified')
