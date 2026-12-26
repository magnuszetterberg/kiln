# Test data

* `lamp.glb`, `lamp.obj`, and `lamp.stl` are made with [Sculta](https://github.com/wrong-nebula/sculta) 0.5.1 from `lamp.sculta`: `sculta eval --strict --scene --out lamp.glb lamp.sculta`
* `crate.glb` is made the same way from `crate.sculta`, without `--scene`. Its own tangents point toward the bottom of the image, which is the wrong way for glTF
* `tone.*` and `long.mp3` are 440 Hz sine waves made with ffmpeg
* `maya_cube.fbx` is `data/maya_cube_7500_binary.fbx` from [ufbx](https://github.com/ufbx/ufbx). Its license is in `third_party/ufbx`
