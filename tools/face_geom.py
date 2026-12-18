"""Spacez face geometry, shared by the painter (face_paint.py), the 3D bake (render_pedal.py) and the skin. No imports.

Face units: 750 wide x 480 tall (hundredths of an inch), origin top left (the back left corner of the pedal's top).
Positions were measured off the straight-on product photo (briefs/Spacez-ref/photo_front.jpg): a wide black
brushed-aluminium pedal in a grey cast chassis, six knobs along the back, an encoder and four knobs staggered under
them, a full-width display band, then three footswitches with the two marks between them.
Model space (Blender): inches, x to the right, y to the back (top of the pedal), z up, origin under the box's centre.
"""
FW, FH = 750, 480
PED_W = 7.50                         # inches across
PED_L = PED_W * FH / FW              # 4.80 deep
PED_H = 1.42                         # the chassis, without hardware
UNIT = PED_W / FW                    # inches per face unit
RIM = 13                             # the grey chassis lip round the black top plate, face units

# the ten knobs, by the plugin's parameter names: (u, v)
ROW1_V, ROW2_V = 71, 147
KNOBS = {"Mix": (78, ROW1_V), "Decay": (196, ROW1_V), "Size": (313, ROW1_V), "Delay": (431, ROW1_V),
         "Low": (549, ROW1_V), "High": (666, ROW1_V),
         "Knob 7": (254, ROW2_V), "Knob 8": (372, ROW2_V), "Knob 9": (490, ROW2_V), "Knob 10": (608, ROW2_V)}
ROW1 = ("Mix", "Decay", "Size", "Delay", "Low", "High")
ROW2 = ("Knob 7", "Knob 8", "Knob 9", "Knob 10")
KNOB_R = {1: 29.0, 2: 26.5}          # cap radius by row, face units
ARC_R = 41.0                         # the white scale arc round Decay .. High
ARCS = ("Decay", "Size", "Delay", "Low", "High")
ENCODER = (137, 150)                 # the algorithm encoder
ENC_R = 31.0
LABEL1_V, LABEL2_V = 119, 187        # baselines' centres of the two label rows

# the display band (a smoked lens across the whole plate)
DISP = (RIM + 2, 213, FW - RIM - 2, 299)          # u0, v0, u1, v1
DISP_COLS, DISP_ROWS, DISP_CHARS = 5, 7, 12        # a 12-character dot matrix
DISP_TEXT = (150, 226, 600, 286)                   # where the characters sit inside the lens

# lower panel
FS = {"Active": (81, 404), "Freeze": (375, 404), "Next": (669, 404)}
LEDS = {"Active": (62, 333), "Freeze": (430, 333)}
LED_R = 6.4
SCREWS = ((30, 116), (720, 116), (30, 340), (720, 340))
MARK = (150, 381, 152)               # the Greasy.wtf mark: left, top, width (between the first two footswitches)
WORD = (522, 404, 27)                # the wordmark: centre u, centre v, cap height


def model_xy(u, v):
    """Face units -> model x, y."""
    return (u - FW / 2.0) * UNIT, (FH / 2.0 - v) * UNIT
