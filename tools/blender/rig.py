"""Skeleton of the game in Blender space (x = rider's left, -y = forward, z = up, ground at 0)."""
import numpy as np
from mathutils import Vector, Matrix

PELVIS_H = 0.96
S = 0.70710678
def g(x, y, z): return Vector((-z, -x, y + PELVIS_H))   # game -> Blender

NAMES = ['pelvis', 'spine', 'chest', 'neck', 'head', 'clav_l', 'clav_r', 'uarm_l', 'uarm_r', 'farm_l', 'farm_r',
         'hand_l', 'hand_r', 'thigh_l', 'thigh_r', 'shin_l', 'shin_r', 'foot_l', 'foot_r', 'hood', 'pack', 'string']
ID = {n: i for i, n in enumerate(NAMES)}

# Joint -> end of every bone in the game's bind pose
sho = lambda s: g(0, 0.415, 0.195 * s)
arm = lambda s, d: g(0, 0.415 - S * d, (0.195 + S * d) * s)
GAME = {
    'pelvis': (g(0, 0, 0), g(0, 0.12, 0)), 'spine': (g(0, 0.12, 0), g(0, 0.30, 0)), 'chest': (g(0, 0.30, 0), g(0, 0.50, 0)),
    'neck': (g(-0.005, 0.50, 0), g(0, 0.645, 0)), 'head': (g(0, 0.645, 0), g(0, 0.80, 0)),
}
for s, k in ((-1, 'l'), (1, 'r')):
    GAME['clav_' + k] = (g(0, 0.425, 0.03 * s), sho(s))
    GAME['uarm_' + k] = (sho(s), arm(s, 0.29))
    GAME['farm_' + k] = (arm(s, 0.29), arm(s, 0.55))
    GAME['hand_' + k] = (arm(s, 0.55), arm(s, 0.73))
    GAME['thigh_' + k] = (g(0, -0.025, 0.102 * s), g(0, -0.455, 0.108 * s))
    GAME['shin_' + k] = (g(0, -0.455, 0.108 * s), g(0, -0.875, 0.112 * s))
    GAME['foot_' + k] = (g(0, -0.875, 0.112 * s), g(0.15, -0.94, 0.112 * s))

# The same joints measured on the Blender Studio base mesh
def base(kind='male'):
    B = {'pelvis': ((0, .012, .88), (0, .012, 1.0)), 'spine': ((0, .012, 1.0), (0, .012, 1.18)), 'chest': ((0, .012, 1.18), (0, .015, 1.385)),
         'neck': ((0, .015, 1.385), (0, -.025, 1.530)), 'head': ((0, -.025, 1.530), (0, -.025, 1.684))}
    for s, k in ((1, 'l'), (-1, 'r')):
        B['clav_' + k] = ((.03 * s, .0, 1.345), (.190 * s, .030, 1.335))
        B['uarm_' + k] = ((.190 * s, .030, 1.335), (.290 * s, .012, 1.075))
        B['farm_' + k] = ((.290 * s, .012, 1.075), (.374 * s, -.045, .860))
        B['hand_' + k] = ((.374 * s, -.045, .860), (.425 * s, -.105, .720))
        B['thigh_' + k] = ((.088 * s, .010, .855), (.140 * s, .015, .455))
        B['shin_' + k] = ((.140 * s, .015, .455), (.178 * s, .055, .085))
        B['foot_' + k] = ((.178 * s, .055, .085), (.225 * s, -.10, .02))
    return {k: (Vector(a), Vector(b)) for k, (a, b) in B.items()}

BODY_BONES = list(base().keys())
PARENT = {'spine': 'pelvis', 'chest': 'spine', 'neck': 'chest', 'head': 'neck'}
for k in 'lr':
    PARENT.update({'clav_' + k: 'chest', 'uarm_' + k: 'clav_' + k, 'farm_' + k: 'uarm_' + k, 'hand_' + k: 'farm_' + k,
                   'thigh_' + k: 'pelvis', 'shin_' + k: 'thigh_' + k, 'foot_' + k: 'shin_' + k})
