# CCXVis Batch help

Use Batch to export contour PNGs and MP4s from saved CalculiX FRD results. CCXVis runs jobs in manifest order and publishes each finished export.

## Terminal commands

| Command | Action |
| --- | --- |
| `ccxvis --batch jobs.json` | Run a JSON manifest without prompts. Use this in shell scripts. |
| `ccxvis --batch-menu` | Open the terminal menu. Choose **1** to enter a manifest path, **2** to read the help, or **0** to quit. A batch launched from the menu returns its exit status when it finishes. |
| `ccxvis --batch --help` | Print the Batch quick reference. `ccxvis --batch-help` is equivalent. |
| `ccxvis --help` | List all CCXVis command-line options. |

Use `./build/ccxvis` from the source checkout if that is where you built the executable. When entering a path in the terminal menu, enter it without shell quotes. Paths may contain spaces.

Batch capture requires a Linux desktop with working OpenGL or an OpenGL-capable virtual X display. A temporary viewport may appear during capture. Menu navigation and command-line help are available without a display. MP4 also requires `ffmpeg` on `PATH` with the `libx264` or `libopenh264` encoder.

## Write a manifest

Save the example as `jobs.json`. Replace the inputs with your FRD files and select the fields and frames available in those files.

```json
{
  "version": 1,
  "view": {
    "camera": "isometric",
    "colormap": "viridis",
    "color_steps": 8,
    "size": [1280, 800]
  },
  "jobs": [
    {
      "input": "run-a.frd",
      "field": "STRESS",
      "component": "mises",
      "frame": "last",
      "output": "exports/run-a-stress.png"
    },
    {
      "input": "run-b.frd",
      "field": "NDTEMP",
      "component": "T",
      "frames": {"first": 1, "last": 4},
      "fps": 12,
      "output": "exports/run-b-temperature.mp4",
      "view": {"camera": "front", "range": [300, 600]}
    }
  ]
}
```

`version` must be `1` and `jobs` must be a nonempty array. Each job requires `input`, `output`, `field`, and `component`, plus the frame selector for its output format. Relative input, output, and font paths start at the manifest directory. Resolve a relative manifest path from your working directory.

## Select fields and frames

Use the case-sensitive FRD names for `field` and `component` (for example, `DISP` and `D1`). Derived components require compatible source channels. Frame numbers start at 1 and follow the original saved frame order, including frames that lack the requested field. Use `"last"` for the final saved frame.

| Compatible field | Derived component keys |
| --- | --- |
| Recognized vectors such as `DISP`, `VELO`, `V3DF`, `FORC`, `FLUX` | `magnitude` |
| Stress, `TOSTRAIN`, `MESTRAIN`, `THSTRAIN` | `principal_max`, `principal_mid`, `principal_min` |
| `STRESS`, `STRNEG`, `STRMID`, `STRPOS` | `mises`, `max_shear`, `tresca`, `mean`, `triaxiality`, `safety_factor` |
| `CONTACT` | `positive_pressure`, `slip`, `contact_shear` |

For `safety_factor`, include a positive `yield_strength` in the job, in the same units as stress. The example below assumes one uniform yield strength of 250 across the model. The result is yield strength divided by nodal von Mises stress. Zero von Mises stress gives an undefined ratio.

```json
{"version":1,"jobs":[{"input":"beam.frd","field":"STRESS","component":"safety_factor","yield_strength":250,"frame":"last","output":"safety.png"}]}
```

| Output | Frame selection |
| --- | --- |
| `.png` | Specify `frame` as a number or `"last"`. |
| `.mp4` | Specify `frames.first` as a number and `frames.last` as a number or `"last"`. This inclusive span must have at least two frames in one analysis series, each with the selected field and component. Optional `fps` is an integer from 1 to 120 and defaults to 12. |

## Set the view

The top-level `view` is optional. A job can override any individual key in its own `view`. The camera fits the first frame, including any requested deformation, and holds its view through the movie. By default the legend uses one finite scalar range across all selected frames. The MP4 includes the current step, increment, or mode label and one video frame per saved result frame. MP4 uses the same FFmpeg encoders as interactive export and pads odd dimensions to the next even pixel.

| View key | Values | Default |
| --- | --- | --- |
| `camera` | `isometric`, `front`, `back`, `right`, `left`, `top`, `bottom` | `isometric` |
| `projection` | `orthographic`, `perspective` | `orthographic` |
| `visualization` | `surface`, `edge`, `mesh`, `featured-edge`, `featured-edge-with-mesh` | `surface` |
| `colormap` | `rainbow`, `viridis`, `inferno`, `plasma`, `cool-to-warm`, `jet` | `rainbow` |
| `color_steps` | Integer from 2 to 256, or `null` for continuous color | Continuous |
| `background` | Grayscale integer from 0 (black) to 255 (white) | 245 (White Smoke) |
| `legend_font` | Path to a font file, or `null` for the built-in font | Built-in Sans |
| `legend_size_pt` | Integer from 8 to 32 points | 18 |
| `deformation_scale` | Number from 0.000001 to 1000000, or `null` for the undeformed mesh | Undeformed |
| `section` | Object such as `{"axis":"x","coordinate":12.5,"keep":"positive"}`, or `null`. Axes are `x`, `y`, and `z`. Either `positive` or `negative` selects the side to keep. | No section |
| `size` | `[width, height]` in pixels, each an integer from 1 to 8192 | `[1280, 800]` |
| `range` | `[minimum, maximum]` with finite limits in ascending order, or `null` for automatic limits | Automatic |

## Interpret the result

CCXVis checks the manifest and rejects duplicate destinations before running any jobs. It creates destination directories as needed, publishes completed exports without overwriting existing files, and continues to the next job after a failure. Check the terminal output for the job number, error message, and final counts.

| Exit status | Meaning |
| --- | --- |
| `0` | Every job saved successfully, or the command displayed help or quit the menu. |
| `1` | At least one job failed. Any successful jobs still have their output files. |
| `2` | A command-line argument or the manifest is invalid. |

| Message | What to check |
| --- | --- |
| `Invalid batch manifest` | Check the path, JSON syntax, version, required keys, and duplicate destinations. |
| A frame is missing the field or component | Check the case-sensitive names and frame numbers. An MP4 span must stay within one analysis series. |
| No usable displacements | Check that all requested frames contain complete displacement vectors, or set `deformation_scale` to `null`. |
| `Output already exists` | Choose a new filename or move the existing file before rerunning. |
| OpenGL viewport is unavailable | Run the command from a working OpenGL desktop or virtual X session. |
| FFmpeg cannot start or encode | Run `ffmpeg -version` in the same shell and confirm that the installation provides a supported H.264 encoder. |
