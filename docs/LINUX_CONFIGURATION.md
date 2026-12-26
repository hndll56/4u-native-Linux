# Configuration

| What | Where (XDG defaults) |
|---|---|
| Settings | ~/.config/mh4u-linux-unofficial/settings.ini |
| Profiles and prepared games | ~/.local/share/mh4u-linux-unofficial/profiles/<id>/ |
| Saves (shared by profiles) | ~/.local/share/mh4u-linux-unofficial/user/ |
| Logs | ~/.local/state/mh4u-linux-unofficial/{mh4u-linux,preparation}.log |

XDG_*_HOME is honoured when it is an absolute path. The cache directory is resolved but not used yet (the runtime
keeps its own caches under the user folder).

Files are `key = value` lines, written atomically. Unknown keys are kept. A bad value becomes the default, with a
warning. profile.ini: name, game_dir, code_lib, user_dir (empty: shared), prepared, version; relative paths are
relative to the profile's folder. The save format is the runtime's, unchanged.

Keys: `bind.<a|b|x|y|up|down|left|right|l|r|start|select|zl|zr>` = SDL key names, several as `F | Mouse Right`.
Setting a key replaces that button's keyboard binding. Duplicates are warned about, not refused.

Deadzone: `deadzone_left`, `deadzone_right` (0-90 %) act on each controller stick axis before upstream's mapper.
0 (default) is upstream's behaviour. Upstream's own per-binding `deadzone` parameter is not used, because it replaces a
whole binding, keyboard keys included.
