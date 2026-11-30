"""
Fix Farm/Zombie ambient audio so it plays as comfortable, non-directional 2D ambience.

Targets:
  - /Game/Dev_Blueprint/Maps/Lvl_Farm
  - /Game/Dev_Blueprint/Maps/Lvl_Combat

For every AmbientSound actor in each level, this script:
  - Disables spatialization so ambience never pans with camera/player orientation.
  - Enables attenuation override so the component uses an explicit, script-controlled
    attenuation state instead of inheriting a spatial asset profile.
  - Sets a gentle volume multiplier (Farm: 0.12, Combat: 0.10).
  - Leaves auto_activate enabled so normal level/audio systems can play it; runtime
    dimension-aware switching can still be handled by DimensionShiftSubsystem.

Run headless (fw-boss should execute after review):
  UnrealEditor-Cmd.exe <uproject> -ExecutePythonScript="<this file>" -nopause -unattended -nosplash -nosound -NullRHI
"""

import unreal

FARM_LEVEL = "/Game/Dev_Blueprint/Maps/Lvl_Farm"
COMBAT_LEVEL = "/Game/Dev_Blueprint/Maps/Lvl_Combat"

# Comfortable 2D ambience levels requested by playtest.
LEVEL_VOLUME = {
    FARM_LEVEL: 0.12,
    COMBAT_LEVEL: 0.10,
}


def log(msg):
    unreal.log_warning(f"[AMBIENCE_FIX] {msg}")


def get_audio_component(actor):
    """Return the AmbientSound's AudioComponent defensively across UE Python API variants."""
    if not actor:
        return None

    # AmbientSound usually exposes this direct accessor in UE Python.
    try:
        comp = actor.get_audio_component()
        if comp:
            return comp
    except Exception:
        pass

    try:
        comp = actor.get_component_by_class(unreal.AudioComponent)
        if comp:
            return comp
    except Exception:
        pass

    try:
        comp = actor.get_editor_property("audio_component")
        if comp:
            return comp
    except Exception:
        pass

    return None


def apply_2d_ambience_settings(audio_comp, volume_multiplier, actor_label):
    """Apply non-directional 2D ambience settings to an AudioComponent."""
    if not audio_comp:
        log(f"SKIP {actor_label}: missing AudioComponent")
        return False

    changed = False

    try:
        audio_comp.modify()
    except Exception:
        pass

    # 2D, non-directional playback: no left/right panning from world position.
    try:
        audio_comp.set_editor_property("allow_spatialization", False)
        changed = True
    except Exception as e:
        log(f"WARN {actor_label}: could not set allow_spatialization: {e}")

    # Explicit attenuation override as requested. We also clear attenuation distances
    # defensively so the sound cannot fade out while walking across the map.
    try:
        audio_comp.set_editor_property("override_attenuation", True)
        changed = True
    except Exception as e:
        log(f"WARN {actor_label}: could not set override_attenuation: {e}")

    try:
        att = audio_comp.get_editor_property("attenuation_overrides")
        if att:
            # No distance falloff / no spatialized attenuation behavior.
            try:
                att.set_editor_property("attenuation_shape", unreal.AttenuationShape.SPHERE)
            except Exception:
                pass
            try:
                att.set_editor_property("attenuation_shape_extents", unreal.Vector(1000000.0, 0.0, 0.0))
            except Exception:
                pass
            try:
                att.set_editor_property("falloff_distance", 0.0)
            except Exception:
                pass
            try:
                # UE 5.x names for disabling distance-based attenuation & spatialization.
                att.set_editor_property("spatialize", False)
                att.set_editor_property("attenuate", False)
            except Exception:
                pass
            try:
                audio_comp.set_editor_property("attenuation_overrides", att)
            except Exception as e:
                log(f"WARN {actor_label}: could not apply attenuation_overrides: {e}")
    except Exception as e:
        log(f"WARN {actor_label}: could not read attenuation_overrides: {e}")

    # Gentle volume requested by playtest feedback.
    try:
        audio_comp.set_editor_property("volume_multiplier", float(volume_multiplier))
        changed = True
    except Exception as e:
        log(f"WARN {actor_label}: could not set volume_multiplier: {e}")

    # Keep auto-activation enabled; DimensionShiftSubsystem may still control active
    # dimension playback at runtime.
    try:
        audio_comp.set_editor_property("auto_activate", True)
        changed = True
    except Exception as e:
        log(f"WARN {actor_label}: could not set auto_activate: {e}")

    return changed


def fix_level(level_path):
    volume_multiplier = LEVEL_VOLUME.get(level_path)
    if volume_multiplier is None:
        log(f"ERROR: no configured volume for {level_path}")
        return False

    if not unreal.EditorAssetLibrary.does_asset_exist(level_path):
        log(f"ERROR: level does not exist: {level_path}")
        return False

    world = unreal.EditorLoadingAndSavingUtils.load_map(level_path)
    if not world:
        log(f"ERROR: failed to load level: {level_path}")
        return False

    actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    if actor_sub:
        actors = actor_sub.get_all_level_actors()
    else:
        # Fallback for older/editor subsystem availability differences.
        actors = unreal.EditorLevelLibrary.get_all_level_actors()

    ambient_actors = []
    for actor in actors:
        if not actor:
            continue
        try:
            if isinstance(actor, unreal.AmbientSound):
                ambient_actors.append(actor)
        except Exception:
            # Defensive: skip actors with unexpected Python proxy state.
            continue

    log(f"{level_path}: found {len(ambient_actors)} AmbientSound actor(s)")

    modified = 0
    for actor in ambient_actors:
        try:
            label = actor.get_actor_label()
        except Exception:
            label = str(actor)

        audio_comp = get_audio_component(actor)
        if apply_2d_ambience_settings(audio_comp, volume_multiplier, label):
            modified += 1
            log(
                f"UPDATED {label}: allow_spatialization=False, override_attenuation=True, "
                f"volume_multiplier={volume_multiplier:.2f}, auto_activate=True"
            )

    saved = unreal.EditorLoadingAndSavingUtils.save_map(world, level_path)
    log(f"SAVED {level_path}: {saved} (modified {modified}/{len(ambient_actors)} AmbientSound actors)")
    return bool(saved)


def main():
    log("Starting ambient audio fix for Farm and Combat levels")
    results = {}
    for level_path in (FARM_LEVEL, COMBAT_LEVEL):
        try:
            results[level_path] = fix_level(level_path)
        except Exception as e:
            log(f"ERROR processing {level_path}: {e}")
            results[level_path] = False

    ok_all = all(results.values()) and len(results) == 2
    log(f"COMPLETE: success={ok_all} details={results}")
    if not ok_all:
        raise RuntimeError(f"Ambient audio fix failed: {results}")


if __name__ == "__main__":
    main()
