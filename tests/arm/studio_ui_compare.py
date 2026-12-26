#!/usr/bin/env python3
"""Pair the same task intention: reference before / R4 after, with respective physical routes."""
from pathlib import Path
from edition import png
import sys
root=Path(sys.argv[1])
names=['home_engineer','units','unit_result','constants','engineering','data','measure_result','chance_result','complex_result','guide','analysis']
for lang in (0,1):
    for group in range(0,len(names),4):
        items=names[group:group+4]
        frames=[(root/side/f'{name}-{lang}.lcd').read_bytes() for name in items for side in ('before','after')]
        for frame in frames:
            assert len(frame)==128*127
        png(root/f'paired-{lang}-{group//4}.png',frames,2,2)
        print('PAIR',lang,', '.join(items))
# Concise feature preview, four actual R4 frames, no invented artwork.
for lang in (0,1):
    selected=('units_picker','analysis_query','measure_result','complex_result')
    png(root/('preview-zh.png' if lang else 'preview-en.png'),
        [(root/'after'/f'{name}-{lang}.lcd').read_bytes() for name in selected],2,2)
    print('PREVIEW',lang,', '.join(selected))
