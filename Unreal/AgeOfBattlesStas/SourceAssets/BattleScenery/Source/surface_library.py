"""Surface families, physical repeat size in metres, and tint variations within each family."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TILES = ROOT / 'Models' / 'Textures'
# Shadow, sunlit colour, repeat width, and strength of the large-scale ground variation.
SURFACES = {
    'Turf': ('29330f','847833',4.0,.76),
    'Earth': ('29190e','86552a',2.4,.42),
    'Sand': ('614932','b49a63',2.0,.24),
    'Timber': ('221711','71471f',2.25,0),
    'Bark': ('21190f','684423',1.45,0),
    'Stone': ('28302b','777761',2.8,.12),
    'Masonry': ('4b4c42','94856b',2.15,0),
    'Plaster': ('787058','c4b598',2.8,0),
    'Brick': ('4a2920','9c563b',1.55,0),
    'Tile': ('54231c','9e5133',2.45,0),
    'Slate': ('253034','66716e',2.1,0),
    'Canopy': ('102d17','52682c',2.6,.33),
    'Water': ('143432','355e58',3.65,0),
    'Frost': ('849ba2','dce1db',3.2,.1),
    'Iron': ('333732','798080',.85,0),
    'Cloth': ('9a875e','d6c6a0',.55,0),
    'Glass': ('274342','658583',1.5,0),
}
# Tint map values are sRGB multipliers. Keep the high end to retain the surface's colour.
SWATCHES = {
    'sod':('Turf','e3e3d6'), 'lightgrass':('Turf','fff1bb'), 'meadow':('Turf','f9f4d0'),
    'shadegrass':('Turf','c2cead'), 'chalk':('Sand','ffead0'), 'soil':('Earth','f1e0cf'),
    'darksoil':('Earth','c8c0bb'), 'clay':('Earth','ffdeb4'), 'sand':('Sand','fff2cd'),
    'gravel':('Stone','f7e5cd'), 'stone':('Stone','efece0'), 'rockdark':('Stone','c9d1c9'),
    'rocklight':('Stone','fffae8'), 'plaster':('Plaster','fff6e2'), 'brick':('Brick','fff3e7'),
    'redtile':('Tile','ffede4'), 'rooflight':('Tile','fff5cc'), 'slate':('Slate','edf4fa'),
    'roofdark':('Slate','c4cbd0'), 'wood':('Timber','f4e3d4'), 'woodlight':('Timber','fff5dc'),
    'bark':('Bark','f1e4d8'), 'deep':('Timber','9ba8a3'), 'iron':('Iron','e5e9e9'),
    'glass':('Glass','e3edf3'), 'leaf':('Canopy','d9e3bd'), 'leafdark':('Canopy','aabdac'),
    'leaflight':('Canopy','fff2bf'), 'pine':('Canopy','b6cbba'), 'reed':('Turf','ffe09a'),
    'water':('Water','eff8fb'), 'ice':('Frost','c8e3f2'), 'snow':('Frost','fffcfa'),
    'linen':('Cloth','fffae8'), 'ochre':('Timber','fff4c9'), 'flag':('Cloth','c2674d'),
    'coat':('Cloth','829bb4'), 'hat':('Cloth','515c69'), 'boots':('Bark','ab9e92'),
    'flesh':('Plaster','ecc195'), 'fleshlight':('Plaster','f9d1ab'),
    'doorwood':('Timber','d1bfa9'), 'trimwood':('Timber','fff5db'),
    'cutstone':('Stone','faf0cd')
}

def specular_for(family):
    return {'Water':.095,'Glass':.48,'Iron':.5,'Frost':.32,'Slate':.23,'Tile':.24,
            'Timber':.17,'Bark':.13,'Canopy':.13}.get(family,.12)

def surface_for(model, swatch):
    family = SWATCHES[swatch][0]
    if swatch == 'cutstone':
        return 'Stone'
    if family == 'Stone' and model.startswith(('Farmhouse','FarmPlinth','Barn','Church','Gate','ParkWall','Wall','Watchtower','Windmill')):
        return 'Masonry'
    return family
