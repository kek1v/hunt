"""Start Simulate In Editor (Alt+S) as soon as the Level Editor viewport is ready."""

import unreal

_state = {
    "handle": None,
    "ticks": 0,
    "world_ready_ticks": 0,
    "last_request_tick": -100,
    "attempts": 0,
    "done": False,
}


def _cleanup():
    if _state["done"]:
        return
    _state["done"] = True
    if _state["handle"] is not None:
        try:
            unreal.unregister_slate_post_tick_callback(_state["handle"])
        except Exception:
            pass
        _state["handle"] = None
    try:
        unreal.EditorPythonScripting.set_keep_python_script_alive(False)
    except Exception:
        pass


def _on_tick(delta_seconds):
    if _state["done"]:
        return
    _state["ticks"] += 1

    le = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    ues = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    if not le or not ues:
        if _state["ticks"] > 1800:
            unreal.log_warning("[PlaySimulate] Timed out waiting for editor subsystems.")
            _cleanup()
        return

    if le.is_in_play_in_editor():
        unreal.log("[PlaySimulate] Simulate In Editor (Alt+S) session is active.")
        _cleanup()
        return

    if not ues.get_editor_world():
        if _state["ticks"] > 1800:
            unreal.log_warning("[PlaySimulate] Timed out waiting for editor world.")
            _cleanup()
        return

    _state["world_ready_ticks"] += 1
    if _state["world_ready_ticks"] < 10:
        return

    if _state["ticks"] - _state["last_request_tick"] >= 25:
        _state["attempts"] += 1
        _state["last_request_tick"] = _state["ticks"]
        unreal.log(f"[PlaySimulate] Requesting Simulate In Editor (attempt {_state['attempts']})...")
        le.editor_play_simulate()

    if _state["attempts"] >= 8 and _state["ticks"] - _state["last_request_tick"] >= 20:
        unreal.log_warning("[PlaySimulate] Could not start Simulate In Editor (no active level viewport?).")
        _cleanup()


le_now = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
if le_now and le_now.is_in_play_in_editor():
    unreal.log("[PlaySimulate] Play/Simulate session is already running.")
else:
    unreal.EditorPythonScripting.set_keep_python_script_alive(True)
    _state["handle"] = unreal.register_slate_post_tick_callback(_on_tick)
