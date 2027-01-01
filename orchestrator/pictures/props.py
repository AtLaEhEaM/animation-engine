"""Ready things for scenes. Each is drawn on a grid like the model's own things, in the short form of shapes.parts_of().

size is the height in the world at size "medium"; Balthazar is about 530 high there. grip is where a hand holds it,
tip where something hooks on, deck where somebody stands on it, and rest what it does by itself. moves says which of its
parts move by themselves, as in more_props.py.
"""
import re

from .more_props import MORE
from .shapes import around, parts_of
from .world_props import WORLD


def prop(size, about, drawing, grip=None, tip=None, deck=None, rest="still", called="", moves=None):
    parts = parts_of(drawing)
    return {"size": size, "about": about, "called": called or about, "parts": parts, "grip": grip, "tip": tip, "deck": deck, "rest": rest, "moves": moves or {}, "box": around(parts)}


PROPS = {
    # Fishing and water
    "fishing_rod": prop(640, "rod with line and hook", "stick 60 38 104 3 brown -32; stick 21 63 26 5 dark_brown -32; circle 30 62 9 9 silver; stick 104 78 1 134 white; hook 101 148 8 10 silver thick=2", grip=(16, 67), tip=(101, 150)),
    "boat": prop(250, "rowing boat", "bowl 50 74 150 44 brown; box 50 56 156 9 tan; stick 50 78 118 3 dark_brown", deck=(50, 74), rest="rock"),
    "ship": prop(420, "sailing ship", "stick 50 38 4 76 dark_brown; triangle 71 38 36 56 cream; triangle 33 42 26 46 red; bowl 50 84 100 30 brown; box 50 71 106 6 tan", deck=(50, 80), rest="rock"),
    "fish": prop(120, "fish", "triangle 10 50 44 34 orange 90; leaf 56 50 84 56 orange; triangle 52 26 24 16 red; circle 80 43 15 15 white flat; circle 82 43 6 6 black flat; smile 86 59 12 5 black thick=2", rest="swim"),
    "shark": prop(220, "shark", "triangle 4 46 50 34 grey 90; leaf 62 52 130 54 grey; triangle 60 18 34 34 grey; leaf 72 64 88 18 white; circle 104 42 8 8 white flat; circle 105 42 4 4 black flat; stick 105 60 26 3 black 8", rest="swim"),
    "net": prop(240, "net", "stick 86 78 60 6 brown 45; circle 44 38 78 66 cream; stick 44 38 76 2 grey; stick 44 20 62 2 grey; stick 44 56 62 2 grey; stick 44 38 2 64 grey; stick 24 38 2 52 grey; stick 64 38 2 52 grey; ring 44 38 80 68 brown thick=5", grip=(104, 96), tip=(44, 40)),
    "anchor": prop(230, "anchor", "ring 50 11 18 18 grey thick=6; stick 50 54 11 74 grey; stick 50 32 46 9 grey; smile 50 78 76 30 grey thick=10; triangle 11 64 18 20 grey; triangle 89 64 18 20 grey"),
    "bucket": prop(170, "bucket", "arc 50 26 68 44 grey thick=4; trapezoid 50 68 80 62 silver 180; stick 50 38 86 9 grey", grip=(50, 10)),
    # Boxes and loads
    "box": prop(150, "cardboard box", "box 50 54 92 78 tan; box 50 22 100 16 brown; box 50 58 16 70 cream flat"),
    "crate": prop(170, "wooden crate", "box 50 50 94 94 brown; box 50 12 98 14 tan; box 50 88 98 14 tan; box 50 50 12 92 tan 45"),
    "barrel": prop(200, "barrel", "round_box 50 50 74 98 brown; stick 50 24 80 9 grey; stick 50 76 80 9 grey"),
    "chest": prop(210, "treasure chest", "half_circle 50 30 112 46 brown; box 50 74 112 48 brown; box 50 52 116 8 gold; box 50 58 18 22 gold; circle 50 57 6 6 black flat"),
    "sack": prop(200, "sack", "drop 50 56 88 88 tan; stick 50 24 32 8 dark_brown; triangle 50 10 40 20 tan 180", grip=(50, 22)),
    "money_bag": prop(200, "bag of money", "drop 50 56 90 90 green; stick 50 22 34 8 gold; triangle 50 8 42 20 green 180; circle 50 64 36 36 gold; stick 50 64 6 26 dark_brown", grip=(50, 20)),
    "coin": prop(110, "gold coin", "circle 50 50 92 92 gold; ring 50 50 62 62 brown thick=3; stick 50 50 8 40 brown", rest="bob"),
    "gift": prop(170, "present", "box 50 60 84 74 red; box 50 28 94 18 red; box 50 56 14 86 yellow; leaf 32 12 36 18 yellow 24; leaf 68 12 36 18 yellow -24"),
    "trash_can": prop(230, "rubbish bin", "trapezoid 50 60 72 78 grey 180; stick 50 18 84 11 dark_grey; arc 50 9 24 10 dark_grey thick=5; stick 38 60 5 54 dark_grey; stick 50 60 5 54 dark_grey; stick 62 60 5 54 dark_grey"),
    "shopping_cart": prop(300, "shopping cart", "stick 10 20 28 6 red; stick 28 48 5 60 grey -14; trapezoid 62 42 76 44 silver 180; stick 62 34 66 3 grey; stick 62 48 58 3 grey; stick 58 74 60 5 grey; circle 38 88 16 16 black; circle 80 88 16 16 black", grip=(4, 20)),
    "truck": prop(330, "lorry", "box 38 42 116 66 cream; round_box 122 56 46 46 red; box 128 47 24 20 blue; box 60 80 176 9 dark_grey; circle 10 88 26 26 black; circle 62 88 26 26 black; circle 124 88 26 26 black; circle 10 88 11 11 silver; circle 62 88 11 11 silver; circle 124 88 11 11 silver"),
    "car": prop(230, "car", "half_circle 48 38 92 48 red; half_circle 32 42 34 30 blue; half_circle 68 42 34 30 blue; round_box 52 68 156 36 red; circle 10 84 32 32 black; circle 92 84 32 32 black; circle 10 84 13 13 silver; circle 92 84 13 13 silver; circle 126 62 10 10 yellow"),
    # Computers and messages
    "computer": prop(280, "desktop computer", "box 50 88 46 9 grey; box 50 78 14 18 grey; round_box 50 38 112 76 cream; box 50 36 94 56 navy; stick 32 22 38 4 green; stick 40 32 48 4 white; stick 28 42 28 4 yellow"),
    "laptop": prop(230, "laptop", "round_box 50 40 108 74 dark_grey; box 50 40 94 58 blue; trapezoid 50 86 146 16 silver; stick 50 84 60 4 grey"),
    "server": prop(380, "server rack", "round_box 50 50 62 100 dark_grey; box 50 17 50 18 grey; box 50 40 50 18 grey; box 50 63 50 18 grey; box 50 86 50 18 grey; circle 33 17 6 6 green; circle 33 40 6 6 green; circle 33 63 6 6 red; circle 33 86 6 6 yellow; stick 58 17 24 4 black; stick 58 40 24 4 black; stick 58 63 24 4 black; stick 58 86 24 4 black"),
    "phone": prop(230, "smartphone", "round_box 50 50 56 100 black; box 50 48 46 76 teal; circle 50 93 7 7 grey; round_box 50 30 36 14 white; round_box 50 50 36 14 white", grip=(50, 80)),
    "robot": prop(330, "robot", "stick 50 6 3 14 grey; circle 50 3 8 8 red; round_box 50 24 48 32 silver; circle 40 23 11 11 yellow; circle 60 23 11 11 yellow; stick 50 34 22 4 black; round_box 50 62 60 40 blue; stick 14 60 10 38 silver 12; stick 86 60 10 38 silver -12; box 36 91 14 20 grey; box 64 91 14 20 grey; circle 50 60 14 14 red"),
    "email": prop(140, "letter, email", "box 50 50 118 78 cream; triangle 50 34 112 46 white 180; circle 50 56 20 20 red", rest="bob"),
    "password": prop(120, "tag with a password", "round_box 50 50 170 60 yellow; circle -18 50 12 12 brown; star 14 50 24 24 black flat; star 42 50 24 24 black flat; star 70 50 24 24 black flat; star 98 50 24 24 black flat", rest="bob"),
    "paper": prop(190, "sheet of paper", "box 50 50 74 98 white; stick 44 22 44 4 grey; stick 50 38 54 4 grey; stick 50 54 54 4 grey; stick 40 70 34 4 grey"),
    "paper_stack": prop(260, "tall stack of paper", "box 50 92 96 14 white 1; box 53 78 94 14 cream -2; box 47 64 96 14 white 2; box 52 50 92 14 cream; box 48 36 94 14 white -3; box 52 22 92 14 cream 2; box 50 8 90 14 white"),
    "book": prop(180, "thick book", "round_box 50 50 84 100 red; box 55 50 66 100 red flat; box 50 90 78 12 cream; box 56 30 44 16 yellow; stick 20 48 5 84 dark_brown"),
    "speech_bubble": prop(190, "speech bubble", "triangle 24 82 26 34 white 200; round_box 50 42 130 70 white; circle 20 42 10 10 grey; circle 50 42 10 10 grey; circle 80 42 10 10 grey", rest="bob"),
    # Locks and defence
    "key": prop(130, "key", "stick 72 50 92 14 gold; box 96 64 10 20 gold; box 112 62 10 16 gold; circle 18 50 54 54 gold; circle 14 50 20 20 dark_brown", grip=(18, 50)),
    "padlock": prop(190, "padlock", "arc 50 28 48 50 silver thick=11; round_box 50 68 82 62 gold; circle 50 62 16 16 black; stick 50 75 7 20 black"),
    "door": prop(470, "door", "box 50 50 58 100 dark_brown; box 50 52 48 94 brown; box 50 29 32 34 tan; box 50 73 32 34 tan; circle 68 52 7 7 gold"),
    "safe": prop(330, "safe with a wheel", "box 22 97 18 10 black; box 78 97 18 10 black; round_box 50 48 98 94 grey; round_box 50 48 78 74 silver; gear 50 48 42 42 dark_grey; circle 50 48 18 18 gold; box 92 28 8 18 dark_grey; box 92 68 8 18 dark_grey"),
    "wall": prop(330, "brick wall", "box 50 50 130 98 red; stick 50 26 128 4 cream; stick 50 50 128 4 cream; stick 50 74 128 4 cream; stick 20 14 4 22 cream; stick 70 14 4 22 cream; stick 44 38 4 22 cream; stick 94 38 4 22 cream; stick 20 62 4 22 cream; stick 70 62 4 22 cream; stick 44 86 4 22 cream; stick 94 86 4 22 cream", deck=(50, 2)),
    "castle": prop(480, "castle", "box 14 50 30 98 grey; box 86 50 30 98 grey; box 50 66 60 66 silver; triangle 14 -10 40 30 red; triangle 86 -10 40 30 red; box 32 30 12 12 silver; box 50 30 12 12 silver; box 68 30 12 12 silver; half_circle 50 82 28 36 dark_brown; box 14 40 8 16 black; box 86 40 8 16 black"),
    "shield": prop(240, "shield", "shield 50 50 80 98 blue; shield 50 48 54 70 silver; star 50 44 34 34 yellow", grip=(50, 50)),
    "sword": prop(330, "sword", "box 50 38 12 72 silver; triangle 50 -2 12 12 silver; stick 50 76 44 8 gold; stick 50 88 9 20 dark_brown; circle 50 99 11 11 gold", grip=(50, 88), tip=(50, -4)),
    "camera": prop(200, "security camera", "box 8 50 12 60 grey; stick 24 50 32 8 grey; round_box 66 46 80 42 white; circle 104 48 28 28 black; circle 104 48 12 12 red"),
    # Trouble
    "bomb": prop(210, "bomb with a fuse", "squiggle 76 12 34 12 brown thick=4 -40; circle 46 60 78 78 black; box 66 26 20 16 dark_grey 38; spiky 92 2 24 24 yellow; circle 32 46 14 14 grey flat", grip=(46, 60), rest="shiver"),
    "fire": prop(260, "flames", "flame 50 52 84 96 red; flame 50 62 58 74 orange; flame 50 74 32 48 yellow", rest="flicker"),
    "explosion": prop(420, "explosion", "spiky 50 50 100 100 red; spiky 50 50 74 74 orange 14; spiky 50 50 46 46 yellow", rest="shiver"),
    "bug": prop(170, "beetle, a software bug", "stick 14 38 34 5 black 25; stick 12 58 34 5 black; stick 16 78 34 5 black -25; stick 86 38 34 5 black -25; stick 88 58 34 5 black; stick 84 78 34 5 black 25; circle 50 22 36 32 black; circle 50 60 66 74 red; stick 50 60 4 70 black; circle 36 50 13 13 black flat; circle 64 50 13 13 black flat; circle 38 72 11 11 black flat; circle 62 72 11 11 black flat; circle 42 18 9 9 white flat; circle 58 18 9 9 white flat", rest="shiver"),
    "ghost": prop(260, "ghost", "ragged 50 50 78 98 white; circle 38 38 12 18 black flat; circle 62 38 12 18 black flat; circle 50 62 14 18 black flat", rest="bob"),
    "skull": prop(210, "skull", "round_box 50 80 46 34 white; circle 50 42 88 80 white; circle 32 46 24 26 black flat; circle 68 46 24 26 black flat; triangle 50 64 10 12 black flat; stick 42 84 3 18 black; stick 50 84 3 18 black; stick 58 84 3 18 black"),
    "thief": prop(420, "burglar with a mask", "round_box 38 88 14 26 black; round_box 62 88 14 26 black; round_box 50 58 48 46 white; stick 50 48 48 6 black; stick 50 60 48 6 black; stick 50 72 48 6 black; stick 22 58 11 40 black 20; stick 78 58 11 40 black -20; circle 50 22 38 38 skin; stick 50 20 40 11 black; circle 42 20 7 7 white flat; circle 58 20 7 7 white flat; half_circle 50 7 40 16 black; smile 50 32 14 5 black thick=2", rest="bob"),
    "warning_sign": prop(260, "warning sign", "stick 50 82 6 46 grey; triangle 50 34 84 74 yellow; stick 50 34 9 26 black; circle 50 54 9 9 black"),
    "storm_cloud": prop(230, "thundercloud", "lightning 52 88 30 50 yellow; cloud 50 40 120 70 dark_grey", rest="bob"),
    "volcano": prop(440, "volcano", "flame 50 2 34 40 orange; trapezoid 50 60 130 88 dark_brown; trapezoid 50 22 60 14 red; drop 38 40 13 40 orange; drop 60 46 13 50 red"),
    "tornado": prop(420, "whirlwind", "stick 50 8 100 14 silver -3; stick 52 26 80 13 grey 3; stick 48 43 62 12 silver -3; stick 52 59 44 11 grey 3; stick 48 74 30 10 silver -3; stick 51 88 16 9 grey 3", rest="shiver"),
    # Tools and machines
    "hammer": prop(260, "hammer", "stick 50 62 12 78 brown; round_box 50 16 74 28 grey", grip=(50, 88), tip=(18, 16)),
    "wrench": prop(260, "spanner", "stick 50 62 14 74 silver; hexagon 50 16 44 36 silver; box 50 4 16 24 dark_grey", grip=(50, 88)),
    "magnifier": prop(260, "magnifying glass", "stick 78 80 50 11 dark_brown 45; circle 42 40 70 70 blue; ring 42 40 72 72 grey thick=8; leaf 32 28 24 9 white -40 flat", grip=(94, 96)),
    "magnet": prop(230, "magnet", "arc 50 42 62 84 red thick=22; box 19 92 26 18 silver; box 81 92 26 18 silver", grip=(50, 10), tip=(50, 100)),
    "broom": prop(400, "broom", "stick 50 38 5 80 tan; trapezoid 50 86 34 28 yellow; stick 50 73 24 5 red", grip=(50, 30), tip=(50, 100)),
    "scissors": prop(220, "scissors", "stick 62 34 9 74 silver 20; stick 38 34 9 74 silver -20; ring 26 82 28 28 red thick=8; ring 74 82 28 28 red thick=8; circle 50 58 7 7 grey", grip=(50, 80)),
    "gear": prop(200, "cogwheel", "gear 50 50 98 98 silver; circle 50 50 46 46 grey; circle 50 50 20 20 black", rest="turn"),
    "machine": prop(380, "strange machine with a funnel", "bowl 28 10 50 26 grey; round_box 50 58 110 72 teal; circle 28 52 28 28 cream; stick 32 48 14 4 red -40; gear 72 58 40 40 gold; box 50 86 90 9 dark_grey; circle 24 78 8 8 red; circle 38 78 8 8 yellow; box 112 74 22 18 dark_grey", rest="shiver"),
    "conveyor": prop(170, "conveyor belt", "box -20 82 10 50 grey; box 120 82 10 50 grey; pill 50 44 210 38 dark_grey; circle -36 44 22 22 silver; circle 7 44 22 22 silver; circle 50 44 22 22 silver; circle 93 44 22 22 silver; circle 136 44 22 22 silver", deck=(50, 25)),
    "pipe": prop(200, "pipe", "box 50 50 190 44 green; box -44 50 22 62 green; box 144 50 22 62 green"),
    "tap": prop(230, "water tap that drips", "stick 40 14 46 9 red; box 40 28 9 22 silver; box 34 46 72 26 silver; box 66 62 24 36 silver; drop 66 94 15 22 blue"),
    "ladder": prop(480, "ladder", "stick 30 50 6 100 brown; stick 70 50 6 100 brown; stick 50 14 42 5 tan; stick 50 32 42 5 tan; stick 50 50 42 5 tan; stick 50 68 42 5 tan; stick 50 86 42 5 tan"),
    "rocket": prop(420, "rocket", "flame 50 96 22 30 orange 180; triangle 26 72 26 34 red; triangle 74 72 26 34 red; leaf 50 44 94 46 white 90; circle 50 34 19 19 blue; stick 50 60 36 5 red", deck=(50, 10), rest="shiver"),
    "clock": prop(210, "clock", "circle 50 50 96 96 red; circle 50 50 76 76 white; stick 50 36 6 32 black; stick 61 50 26 6 black; circle 50 50 9 9 black"),
    "hourglass": prop(280, "hourglass", "triangle 50 30 56 44 blue 180; triangle 50 70 56 44 blue; triangle 50 80 40 22 yellow; triangle 50 40 26 18 yellow 180; box 50 5 72 10 brown; box 50 95 72 10 brown"),
    "scales": prop(330, "pair of scales", "box 50 96 46 8 gold; stick 50 52 6 86 gold; stick 50 14 96 6 gold; stick 6 34 2 40 grey 12; stick -2 34 2 40 grey -12; stick 94 34 2 40 grey -12; stick 102 34 2 40 grey 12; bowl 2 60 40 14 gold; bowl 98 60 40 14 gold", rest="rock"),
    "light_bulb": prop(200, "light bulb, an idea", "circle 50 38 70 74 yellow; box 50 82 32 22 silver; stick 50 80 34 4 grey; squiggle 50 44 28 12 orange thick=3", rest="bob"),
    # People's things
    "table": prop(230, "table", "box 14 62 11 78 dark_brown; box 86 62 11 78 dark_brown; box 50 20 120 14 brown", deck=(50, 12)),
    "bed": prop(260, "bed", "box -26 46 12 96 brown; box 126 62 12 64 brown; box 50 78 150 18 brown; round_box 50 62 146 24 white; round_box 78 56 92 34 blue; round_box -4 46 36 20 cream", deck=(50, 48)),
    "shelf": prop(420, "shelf with things on it", "box 50 50 88 100 dark_brown; box 50 50 74 92 cream flat; box 50 34 80 6 brown; box 50 66 80 6 brown; box 28 19 12 24 red; box 42 21 10 20 blue; box 66 18 14 26 green; box 34 52 24 22 tan; box 68 50 12 26 purple; box 54 84 34 26 orange"),
    "pizza": prop(200, "pizza", "circle 50 50 100 100 tan; circle 50 50 82 82 yellow; circle 34 36 17 17 red; circle 66 40 17 17 red; circle 46 68 17 17 red; circle 72 66 13 13 red; stick 50 50 3 96 brown; stick 50 50 3 96 brown 60; stick 50 50 3 96 brown 120"),
    "cake": prop(230, "cake with a candle", "box 50 72 96 42 pink; stick 50 52 100 14 white; box 50 32 6 26 red; flame 50 12 10 16 yellow; stick 50 76 94 5 white"),
    "coffee": prop(170, "mug of coffee", "ring 84 56 34 40 red thick=9; round_box 48 58 66 74 red; circle 48 24 62 14 dark_brown; squiggle 48 4 34 9 white thick=4", grip=(88, 56)),
    "balloon": prop(300, "balloon", "stick 50 82 1.5 40 grey; triangle 50 62 10 8 red; circle 50 30 52 60 red; leaf 40 18 14 7 white -50 flat", grip=(50, 100), rest="bob"),
    "umbrella": prop(330, "umbrella", "stick 50 60 4 66 dark_brown; hook 46 94 9 14 dark_brown thick=4; half_circle 50 24 110 46 purple; stick 50 24 3 42 pink; stick 32 28 3 36 pink 12; stick 68 28 3 36 pink -12", grip=(50, 86)),
    "crown": prop(150, "crown", "triangle 18 42 32 60 gold; triangle 50 34 38 76 gold; triangle 82 42 32 60 gold; box 50 80 98 26 gold; circle 50 80 13 13 red; circle 22 80 9 9 blue; circle 78 80 9 9 blue"),
    "trophy": prop(260, "trophy", "ring 14 30 32 32 gold thick=7; ring 86 30 32 32 gold thick=7; bowl 50 34 66 64 gold; box 50 72 12 18 gold; box 50 88 48 16 dark_brown; star 50 28 26 26 white", grip=(50, 72)),
    "sign": prop(300, "wooden sign, for a word", "stick 50 70 9 66 dark_brown; box 50 32 124 50 tan; circle -4 14 5 5 dark_brown; circle 104 14 5 5 dark_brown"),
    "arrow": prop(170, "arrow that points right", "arrow 50 50 120 84 yellow", rest="bob"),
    "heart": prop(170, "heart", "heart 50 50 96 90 red; leaf 28 26 24 10 white -40 flat", rest="bob"),
    "star": prop(170, "star", "star 50 50 100 100 yellow", rest="bob"),
    # Nature and animals
    "tree": prop(460, "tree", "box 50 80 14 44 dark_brown; circle 28 42 48 46 green; circle 72 42 48 46 green; circle 50 24 58 54 green"),
    "plant": prop(230, "plant in a pot", "stick 50 48 4 44 dark_green; leaf 32 34 40 18 green 30; leaf 68 28 40 18 green -30; leaf 50 14 34 15 green 90; trapezoid 50 82 44 34 orange 180; stick 50 66 50 8 orange"),
    "mushroom": prop(200, "mushroom", "round_box 50 74 34 50 cream; half_circle 50 32 98 58 red; circle 32 34 14 14 white flat; circle 58 22 14 14 white flat; circle 74 44 11 11 white flat"),
    "rock": prop(180, "rock", "hexagon 50 56 120 86 grey; hexagon 36 44 44 30 silver flat"),
    "moon": prop(210, "moon", "moon 50 50 70 98 yellow", rest="bob"),
    "planet": prop(260, "planet with a ring", "circle 50 50 66 66 purple; stick 50 50 118 9 gold -18", rest="bob"),
    "cat": prop(230, "cat", "squiggle 96 66 34 18 orange thick=8 -50; circle 56 74 66 48 orange; triangle 22 12 20 24 orange -10; triangle 50 12 20 24 orange 10; circle 36 34 48 42 orange; circle 27 32 8 11 black flat; circle 45 32 8 11 black flat; triangle 36 42 7 5 pink 180 flat; box 38 94 10 14 orange; box 74 94 10 14 orange"),
    "duck": prop(170, "rubber duck", "bowl 56 72 88 44 yellow; circle 28 34 46 46 yellow; triangle 0 38 18 20 orange -90; circle 22 28 9 9 black flat; leaf 66 68 36 20 gold", rest="bob"),
    "monster": prop(430, "furry monster", "triangle 24 8 18 26 cream -18; triangle 76 8 18 26 cream 18; round_box 50 54 84 86 purple; circle 34 34 24 24 white; circle 66 34 24 24 white; circle 36 36 9 9 black flat; circle 64 36 9 9 black flat; round_box 50 64 54 24 black; triangle 34 58 12 13 white 180 flat; triangle 50 58 12 13 white 180 flat; triangle 66 58 12 13 white 180 flat; box 30 98 22 12 purple; box 70 98 22 12 purple", rest="shiver"),
    "chicken": prop(260, "chicken", "triangle 2 52 30 34 orange -60; stick 42 92 5 20 orange; stick 58 92 5 20 orange; circle 48 60 70 58 white; leaf 40 62 40 26 cream 10; circle 78 30 36 40 white; circle 70 8 14 14 red; circle 82 6 14 14 red; triangle 100 32 14 18 orange 90; circle 98 44 9 14 red; circle 82 27 8 8 black flat"),
    "panda": prop(330, "panda", "circle 28 8 22 22 black; circle 72 8 22 22 black; circle 50 74 66 56 white; circle 18 66 22 34 black 25; circle 82 66 22 34 black -25; circle 32 98 26 20 black; circle 68 98 26 20 black; circle 50 30 62 54 white; circle 36 30 17 20 black flat 25; circle 64 30 17 20 black flat -25; circle 38 30 6 6 white flat; circle 62 30 6 6 white flat; circle 50 41 11 8 black flat; smile 50 48 14 6 black thick=2"),
    "clown": prop(300, "clown face", "cloud 12 36 40 50 orange; cloud 88 36 40 50 orange; circle 50 52 78 84 white; triangle 50 0 38 38 purple; circle 50 -20 12 12 yellow; circle 34 42 16 20 blue flat; circle 66 42 16 20 blue flat; circle 34 43 7 9 black flat; circle 66 43 7 9 black flat; circle 50 58 20 20 red; bowl 50 78 42 18 red", rest="bob"),
    "jellyfish": prop(260, "jellyfish", "squiggle 28 72 50 10 pink thick=6 90; squiggle 50 76 58 10 pink thick=6 90; squiggle 72 72 50 10 pink thick=6 90; half_circle 50 28 84 56 pink; circle 38 34 9 9 black flat; circle 62 34 9 9 black flat; smile 50 42 12 5 black thick=2", rest="bob"),
    "window": prop(260, "web page in a browser window", "round_box 50 50 140 98 white; round_box 50 10 140 20 grey; circle -10 10 8 8 red flat; circle 2 10 8 8 yellow flat; circle 14 10 8 8 green flat; stick 66 10 80 9 white flat; box 18 52 52 40 blue; stick 82 38 52 5 grey; stick 78 50 44 5 grey; stick 82 62 52 5 grey; round_box 50 86 50 13 green"),
    "button": prop(160, "big red button", "box 50 80 110 30 dark_grey; half_circle 50 46 78 46 red; leaf 38 36 24 9 white -20 flat"),
    "trap": prop(150, "mousetrap with cheese", "box 50 78 130 18 tan; triangle 26 58 34 26 yellow; stick 78 66 66 5 grey; arc 98 48 30 46 silver thick=6; circle 24 62 7 7 orange flat"),
    "house": prop(440, "house", "box 50 66 100 68 cream; triangle 50 14 124 44 red; box 50 78 24 44 brown; box 22 58 20 20 blue; box 78 58 20 20 blue; circle 57 80 4 4 gold"),
    "whale": prop(300, "whale", "triangle 124 34 40 30 blue 150; half_circle 50 50 130 74 blue; box 50 78 128 12 silver flat; circle 12 54 10 10 white flat; circle 11 54 5 5 black flat; squiggle 40 -2 30 14 teal thick=5 90", rest="swim"),
    "snail": prop(170, "snail", "pill 50 84 120 26 tan; circle 40 48 74 74 brown; ring 40 48 42 42 dark_brown thick=7; stick 98 34 4 26 tan -15; stick 110 34 4 26 tan 15; circle 104 58 30 30 tan; circle 99 55 6 6 black flat; circle 110 55 6 6 black flat; smile 104 64 12 5 black thick=2"),
    "elephant": prop(430, "elephant", "box 14 88 20 30 grey; box 66 88 20 30 grey; circle 42 54 98 66 grey; circle 98 34 54 54 grey; circle 80 34 34 46 silver; stick 124 60 13 56 grey -12; circle 108 28 7 7 black flat; triangle 110 58 10 18 white 200")}

PROPS.update({name: prop(size, called.split(",")[0], drawing, called=called, moves=moves[0] if moves else None) for name, (size, called, drawing, *moves) in {**MORE, **WORLD}.items()})
CALLED = {  # Other words for the things above.
    "computer": "pc, desktop, programmer", "server": "data center, datacenter, data centre, website server, hosting", "phone": "smartphone, mobile, cell phone, app, notification", "email": "letter, message, mail, spam, phishing", "password": "passwords, login, credentials, pin",
    "paper": "document, page, contract, note", "money_bag": "wealth, rich, wallet, profit, fortune, loot", "coin": "coins, bitcoin, penny, cent, currency", "clock": "time, hour, hours, minute, minutes, watch, delay", "house": "home, houses, building at home, family home", "tree": "trees, forest, wood",
    "plant": "plants, seedling, growth of a plant", "rock": "stone, rocks, asteroid, meteor", "planet": "planets, saturn, jupiter", "cat": "cats, kitten", "truck": "lorry, van, delivery", "box": "boxes, package, parcel, container", "fire": "flame, flames, burning, burn, heat",
    "explosion": "explosions, explode, bang, blast, boom, detonation", "bomb": "bombs, dynamite, threat", "gear": "cog, mechanism", "machine": "machinery, device", "robot": "ai, robots, bot, artificial intelligence, automation", "trash_can": "bin, garbage, rubbish, trash, waste",
    "coffee": "caffeine, tea, espresso", "book": "books, library, textbook, knowledge", "key": "keys, access", "padlock": "lock, security, encryption, secure", "shield": "protection, defence, defense, firewall, immune system", "skull": "death, poison, danger, dead", "ghost": "ghosts, spirit",
    "trophy": "trophies, prize, victory", "light_bulb": "idea, bulb, invention", "rocket": "rockets, spaceship, spacecraft, launch", "pizza": "slice, lunch", "magnet": "magnetism, magnetic field", "scales": "balance, scale", "ladder": "ladders",
    "car": "taxi, cars on the road", "chicken": "hen", "hammer": "tool, tools, repair", "camera": "photo, picture, photograph", "boat": "rowing boat, speedboat, motorboat", "ship": "sailing ship, vessel", "fish": "fishes", "bottle": "bottles"}


def plain(words):
    """Words without endings, so that pistons are a piston."""
    return [word if len(word) < 4 or word.endswith("ss") else word.removesuffix("s") for word in re.findall(r"[a-z0-9]+", words.lower().replace("'s", ""))]


NAMES = {}  # The words for a thing, and its drawing. What is drawn for exactly this word comes before what is only called so, too.
for own in (True, False):
    for name, each in PROPS.items():
        about = [name.replace("_", " ")] if own else [*each["called"].split(","), *CALLED.get(name, "").split(",")]
        for said in about:
            if plain(said):
                NAMES.setdefault(tuple(plain(said)), name)
LONGEST = max(map(len, NAMES))


def find(what, more={}):
    """The drawing of what these words name, or None. Never something that only comes close: a wrong picture is worse than
    the word itself. The longest name counts, and of two the later, because a car engine is an engine. `more` has other
    drawings by their words, such as the approved ones of drawings.py and a person's own pictures, which come first; what is
    found there is returned."""
    words = plain(what)
    for length in range(min(max([LONGEST, *map(len, more)]), len(words)), 0, -1):
        for begin in range(len(words) - length, -1, -1):
            said = tuple(words[begin:begin + length])
            if found := more.get(said) or NAMES.get(said):
                return found
    return None
