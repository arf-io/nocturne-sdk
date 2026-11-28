"""Old-engine command scripts for the prompt, status, indicator and reader
parity scenes. Each scene is a list of (time_us, command) pairs replayed in
order, advancing the clock to each time first, and the sample times.

Isolated scenes use an 80 x 24 screen, a solid environment and no stars, so
every cell comes from the item under test, the header bar and the stock
prompt row. examples/prompt-catalog defines a scene of the same name."""

BASE = [(0, {'op': 'resize', 'width': 80, 'height': 24}),
        (0, {'op': 'environment', 'style': 'solid', 'stars': 0})]
TIMES = [0, 137000, 350000, 613000, 1200000, 2450000]
STEADY = [0, 613000]


def draft(text, caret=None, weather=False):
    command = {'op': 'draft', 'text': text, 'emitWeather': weather}
    if caret is not None:
        command['caret'] = caret
    return (0, command)


def scene(*steps, times=TIMES, backdrop=False, base=BASE, effects=None):
    return {'steps': base + list(steps), 'times': times, 'backdrop': backdrop, 'effects': effects}


def weather(style='embers', paste='each', intensity=.6):
    return (0, {'op': 'prompt-appearance', 'weather': {'style': style, 'intensity': intensity, 'paste': paste}})


# Keystrokes and pastes on the scene clock, shared with the example.
TYPING = [(0, 'input', 'N'), (80000, 'input', 'o'), (160000, 'input', 'c'), (240000, 'input', 't'),
          (400000, 'paste', 'urne weather'), (700000, 'input', '!'), (900000, 'paste', ' again')]


def typed(script):
    return [(at, {'op': kind, 'text': text}) for at, kind, text in script]


ATLAS = [(0, {'op': 'resize', 'width': 80, 'height': 24}), (0, {'op': 'draft', 'text': 'Write a message', 'caret': 15}),
         (0, {'op': 'prompt-appearance', 'cursor': {'shape': 'bar', 'color': '#a3cabe', 'blinkMs': 0},
              'weather': {'style': 'embers', 'intensity': 0.6, 'paste': 'burst'}})]


MESSAGE = 'Write a message'
SOURCE = 'Editable source é / two words / A second source line'
LONG = ' '.join(f'word{i:02d}' for i in range(18))
GROW = ('First line of a growing prompt\nsecond line that is long enough to wrap around '
        'the eighty column screen width easily\nthird')
VIM = 'line one\nline two'


def cursor(**fields):
    return (0, {'op': 'prompt-appearance', 'cursor': fields})


def framed(**fields):
    return (0, dict({'op': 'prompt', 'presentation': 'framed'}, **fields))


SCENES = {
    'compact-empty': scene(),
    'compact-text': scene(draft(SOURCE)),
    'compact-scroll': scene(draft(LONG)),
    'compact-middle': scene(draft(LONG, caret=40)),
    'compact-select': scene(draft('Select some words'),
                            (0, {'op': 'key', 'key': 'ArrowLeft', 'shift': True}),
                            (0, {'op': 'key', 'key': 'ArrowLeft', 'shift': True}),
                            (0, {'op': 'key', 'key': 'ArrowLeft', 'shift': True})),
    'compact-grow': scene((0, {'op': 'prompt', 'mode': 'grow'}), draft(GROW)),
    'compact-vim-inline': scene((0, {'op': 'prompt', 'mode': 'vim-inline'}), draft(VIM)),
    'compact-vim-full': scene((0, {'op': 'prompt', 'mode': 'vim-full'}), draft(VIM)),
    'cursor-bar': scene(draft(MESSAGE), cursor(shape='bar', color='#a3cabe', blinkMs=0), times=STEADY),
    'cursor-block': scene(draft(MESSAGE, caret=6), cursor(shape='block', color='#c7aed7', blinkMs=0), times=STEADY),
    'cursor-half': scene(draft(MESSAGE), cursor(shape='half', color='#e2a4ad', blinkMs=0), times=STEADY),
    'cursor-underline': scene(draft(MESSAGE), cursor(shape='underline', color='#dcc17e', blinkMs=0), times=STEADY),
    'cursor-braille': scene(draft(MESSAGE), cursor(shape='braille', color='#8ccfc4', blinkMs=0)),
    'cursor-custom': scene(draft(MESSAGE), cursor(shape='custom', glyph='✦', color='#f1ad80', blinkMs=0),
                           times=STEADY),
    'cursor-blink': scene(draft(MESSAGE), cursor(shape='bar', blinkMs=600, duty=.5)),
    'cursor-pulse': scene(draft(MESSAGE), cursor(shape='block', colorMode='pulse', colorPeriodMs=40, blinkMs=0)),
    'cursor-cycle': scene(draft(MESSAGE), cursor(shape='block', colorMode='cycle', colorPeriodMs=2000, blinkMs=0)),
    'framed-marquee': scene(framed(), draft('Framed prompt text')),
    'framed-scroll': scene(framed(), draft(LONG)),
    'framed-grow': scene(framed(mode='grow', border='square'), draft(GROW)),
    'framed-hue': scene(framed(border='double', hueStep=18, hueSpeed=120, huePeriodMs=1000), draft(SOURCE)),
    'framed-select': scene(framed(border='heavy', selectionColor='#6a4c7a', paddingX=2, margin=3),
                           draft('Select the last words here'),
                           (0, {'op': 'key', 'key': 'ArrowLeft', 'shift': True}),
                           (0, {'op': 'key', 'key': 'ArrowLeft', 'shift': True})),
    'framed-plain': scene(framed(border='none', background='#1a2433', alpha=.6, accent='#e2a4ad'),
                          draft('No border, just the strip')),
    'framed-vim-inline': scene(framed(mode='vim-inline'), draft(VIM)),
    'framed-vim-full': scene(framed(mode='vim-full', lineNumbers=True), draft(GROW)),
    # Typing weather: the effect records are compared with the old engine's
    # weather events (prompt-appearance) or field spawns (no appearance).
    'typing-embers': scene(weather(), *typed(TYPING), backdrop=True, effects='weather'),
    'typing-burst': scene(weather(paste='burst'), *typed(TYPING), backdrop=True, effects='weather'),
    'typing-off': scene(weather(paste='off'), *typed(TYPING), backdrop=True, effects='weather'),
    'typing-fields': scene(draft('Draft ', weather=True), *typed(TYPING), backdrop=True, effects='fields'),
    'atlas-prompt-cursor': scene(base=ATLAS, times=STEADY, backdrop=True, effects='fields'),
    'atlas-prompt-typing': scene((0, {'op': 'input', 'text': '!'}), base=ATLAS, times=[350000, 0, 137000, 613000],
                                 backdrop=True, effects='weather'),
}


def area(ident, x, y, w, h, **fields):
    return (0, dict({'op': 'area', 'id': ident, 'x': x, 'y': y, 'width': w, 'height': h}, **fields))


def status(at=0, **fields):
    return (at, dict({'op': 'status'}, **fields))


HORIZONTAL = 'A horizontal marquee scrolls a message longer than its area'
STACKED = 'Line one\nLine two\nLine three'
ACTIONS = [{'id': 1, 'label': 'Inspect evidence', 'event': '/build/inspect', 'value': 40},
           {'id': 2, 'label': 'Keep reading', 'event': '/build/defer', 'value': 40}]
SCENES.update({
    'status-modes': scene(
        area(1, 1, 2, 38, 4, padding=0, border='rounded', alpha=.5),
        status(id=1, area=1, text='Static message stays put', durationMs=0),
        area(2, 41, 2, 38, 4, padding=0, border='square', alpha=.4, speedX=8),
        status(id=2, area=2, text=HORIZONTAL, mode='horizontal', durationMs=0),
        area(3, 1, 7, 38, 4, padding=0, border='double', alpha=.6, speedY=2),
        status(id=3, area=3, text=STACKED, mode='vertical', durationMs=0),
        area(4, 41, 7, 38, 4, padding=0, border='heavy', alpha=.3, fadeMs=800),
        status(id=4, area=4, text='Fading in and out', mode='fade', durationMs=2600),
        area(5, 1, 12, 38, 4, padding=0, border='none', alpha=.7),
        status(id=5, area=5, text='Pop appears at once', mode='pop', durationMs=0),
        area(6, 41, 12, 38, 4, padding=0, border='rounded', alpha=.45, speedX=10),
        status(id=6, area=6, text=HORIZONTAL, mode='horizontal-fade', durationMs=2600),
        area(7, 1, 16, 38, 4, padding=0, border='double', alpha=.5, speedY=1.5, fadeMs=300),
        status(id=7, area=7, text=STACKED, mode='vertical-fade', durationMs=2600)),
    'status-queue': scene(
        (0, {'op': 'material', 'id': 3, 'channels': {'l': 0.8, 'c': 0.09, 'h': 325}}),
        area(2, 2, 3, 60, 5, border='double', alpha=.37, layout='queue', material=3, gapMs=300),
        status(area=2, text='First in the queue', durationMs=400),
        status(area=2, text='Highest priority goes next', durationMs=500, priority=50),
        status(area=2, text='Derived dwell from its length', mode='fade', dwellPerCharacterMs=40,
               minDurationMs=500, maxDurationMs=3000),
        status(at=300000, area=2, text='Posted later, still waits', durationMs=0, priority=10),
        area(3, 2, 10, 60, 4, border='rounded', alpha=.4, layout='queue'),
        status(area=3, text='Counted repeat', durationMs=0, key='k', coalesce='count'),
        status(area=3, text='Counted repeat', durationMs=0, key='k', coalesce='count'),
        status(area=3, text='Counted repeat', durationMs=0, key='k', coalesce='count')),
    'status-actions': scene(
        (0, {'op': 'material', 'id': 2, 'channels': {'l': 0.82, 'c': 0.065, 'h': 180}}),
        area(2, 3, 3, 72, 9, padding=1, border='rounded', alpha=.58, layout='queue', material=2),
        status(id=40, area=2, text='The latest build is ready for inspection.\nThis record stays until acknowledged',
               mode='pop', durationMs=0, important=True, priority=80, actions=ACTIONS + [
                   {'id': 3, 'label': 'A third action wraps onto the next row', 'event': '/x', 'value': 1}])),
    'status-bar': scene(status(id=99, text='Action buttons queue intentions only. Neither a shell nor a provider '
                                         'is invoked by this bar', mode='horizontal', durationMs=0)),
    'status-direct': scene(
        area(2, 4, 3, 50, 10, border='heavy', alpha=.3, layout='direct', speedX=6),
        status(area=2, text='At five, one', x=5, y=1, durationMs=0),
        status(area=2, text='Lower right', x=28, y=5, durationMs=0, mode='fade'),
        area(3, 4, 5, 30, 3, parent=2, padding=0, border='square', alpha=.5),
        status(area=3, text='Nested inside its parent and scrolling past its edge', mode='horizontal',
               durationMs=0)),
    'indicator': scene(
        (0, {'op': 'material', 'id': 3, 'channels': {'l': 0.8, 'c': 0.09, 'h': 325}}),
        (0, {'op': 'indicator', 'id': 1, 'x': 10, 'y': 5, 'sequence': '\u25d0\u25d3\u25d1\u25d2', 'stepMs': 150}),
        (0, {'op': 'indicator', 'id': 2, 'x': 15, 'y': 5,
             'sequence': '\u2801\u2802\u2804\u2840\u2880\u2820\u2810\u2808', 'stepMs': 90}),
        (0, {'op': 'indicator', 'id': 3, 'x': 20, 'y': 5, 'sequence': '0123456789ABCDEF', 'stepMs': 70}),
        (0, {'op': 'indicator', 'id': 4, 'x': 25, 'y': 5, 'sequence': '-\\|/', 'stepMs': 120, 'material': 3}),
        (0, {'op': 'indicator', 'id': 5, 'x': 30, 'y': 5, 'cursor': True})),
})

# The atlas status and indicator states replay their Gallery recipes on a
# 160 x 52 screen. The backdrop is the same recipe without its areas,
# messages and indicators, which the example draws.
import json as _json
from paths import OLD_SDK as _OLD
_RECIPES = {r['id']: r for r in _json.load(open(_OLD / 'native/recipes.json'))}
STRIP = ('area', 'status', 'indicator')
for _name, _recipe in (('atlas-status', 'notifications'), ('atlas-indicator', 'status')):
    SCENES[_name] = {'steps': [(0, {'op': 'resize', 'width': 160, 'height': 52})] +
                     [(0, c) for c in _RECIPES[_recipe]['commands']],
                     'times': [0, 1200000, 137000, 613000, 2450000], 'backdrop': {'strip': STRIP}}

# The window reader: F6 opens the retained window text full screen.
NOTES = '\n'.join(f'Line {i:02d}: the reader pages through retained window text, wrapping long lines at the inner '
                  f'width of the screen.' if i % 3 == 0 else f'Line {i:02d}: short' for i in range(40))
READER = [(0, {'op': 'window', 'id': 1, 'title': 'Field notes', 'text': NOTES, 'width': 30, 'height': 10}),
          (0, {'op': 'key', 'key': 'F6'})]
SCENES['reader-top'] = scene(*READER, times=STEADY)
SCENES['reader-paged'] = scene(*READER, (0, {'op': 'key', 'key': 'PageDown'}), times=STEADY)
SCENES['reader-end'] = scene(*READER, *[(0, {'op': 'key', 'key': 'PageDown'})] * 4, times=STEADY)

# Reduced motion: the same scenes under the old accessibility setting; the
# example ticks with NT_MOTION_REDUCED for a "reduced-" name.
REDUCED = (0, {'op': 'accessibility', 'reducedMotion': True})
for _name in ('compact-empty', 'cursor-braille', 'cursor-blink', 'cursor-pulse', 'status-modes', 'indicator'):
    _spec = SCENES[_name]
    SCENES['reduced-' + _name] = dict(_spec, steps=_spec['steps'][:2] + [REDUCED] + _spec['steps'][2:],
                                      times=[137000, 450000, 1200000])

# The three layout choices that differ between the stock SDK and the old
# engine, each reached exactly through an option.
UNICODE = 'Cafe\u0301 \u4e16\u754c\ttab, na\u00efve'
FULL_ROW = 'First line\n' + ''.join(chr(97 + i % 26) for i in range(76))
LONG_VIM = '\n'.join(f'line {i:02d} of a long vim document' for i in range(22))
SCENES.update({
    'compact-scalar': scene(draft(UNICODE)),
    'typing-scalar': scene(weather(), (0, {'op': 'input', 'text': 'Cafe\u0301'}),
                           (90000, {'op': 'paste', 'text': ' \u4e16\u754c!'}), backdrop=True, effects='weather'),
    'compact-grapheme': scene((0, {'op': 'prompt', 'layout': 'grapheme'}), draft('Wide \u4e16\u754c and plain text')),
    'compact-grow-full-row': scene((0, {'op': 'prompt', 'mode': 'grow'}), draft(FULL_ROW)),
    'compact-vim-full-long': scene((0, {'op': 'prompt', 'mode': 'vim-full'}), draft(LONG_VIM)),
})

# The first-prompt surfaces: the 16 Gallery presets on a 96 x 40 screen,
# and four of them typed into on the scene clock.
import sys as _sys
_sys.path.insert(0, str(_OLD / 'native/examples'))
from first_prompt_studies import build_first_prompt_studies as _first
FIRST_TIMES = [0, 37000, 100000, 613000, 1200000, 1777000, 2400000]
FIRST_TYPING = [(0, 'input', ' '), (120000, 'input', 'a'), (240000, 'input', 'n'), (360000, 'input', 'd'),
                (700000, 'paste', ' more light'), (1500000, 'input', '!')]
for _case in _first():
    _id = _case['id'][len('first-prompt-'):]
    _steps = [(0, c) for c in _case['commands']]
    SCENES['first-' + _id] = {'steps': _steps, 'times': FIRST_TIMES}
    if _id in ('black-creme', 'liquid-linen', 'chromatic-type', 'quiet-machinery'):
        SCENES['first-typed-' + _id] = {'steps': _steps + typed(FIRST_TYPING), 'times': FIRST_TIMES,
                                        'effects': 'fields'}

# Vim modal editing: key sequences replayed one key at a time; the state
# (text, caret, anchor, mode, command line, message) and the frame are
# compared after every key. Keys are old key names; a dict adds modifiers.
VIM_TEXT = 'one two three\nfour, five six\n  seven \u00e9 eight'
VIM_LONG = ('first line\na second line that runs on past the width of the vim band so that it wraps onto a second '
            'visual row\nshort\n\nlast \u00e9 line')
def shift(k): return {'key': k, 'shift': True}
def ctrl(k): return {'key': k, 'ctrl': True}
VIM_BASICS = ['w', 'w', 'x', 'b', 'd', 'w', 'u', '3', 'l', 'i', 'X', 'Y', 'Escape', 'A', '!', 'Escape', 'o', 'n', 'e',
              'w', 'Escape', 'k', 'j', '$', '^', 'D', 'p', 'P', 'u', 'u', '2', 'd', 'd', 'u', '.', 'y', 'y', 'p',
              '"', 'a', 'y', 'w', '"', 'A', 'y', 'e', '"', 'a', 'p', 'c', 'w', 'Z', 'Escape', 'e', 'E', 'B', 'W',
              's', 'q', 'Escape', 'C', 'e', 'n', 'd', 'Escape', 'x', 'X', '.', 'Q', 'd', 'q', 'Escape', 'i',
              '\u00e9', 'Escape', '0', 'x', 'Home', 'End', 'ArrowLeft', shift('ArrowLeft'), shift('ArrowLeft'),
              'x', 'u', ctrl('z'), ctrl('r'), '9', '9', '9', '9', '9', 'Escape', 'g', 'I', 'q', 'Escape', 'O',
              'Enter', 'Escape', '"', '_', 'd', 'd', 'p', 'Backspace', 'Delete', 'a', 'Backspace', 'Escape']
VIM_ROWS = ['0', 'k', 'k', 'j', 'j', 'j', 'k', '$', 'k', 'w', 'j', '5', 'j', '4', 'k', 'x', 'd', 'j', 'u', 'd', 'k',
            'P', 'G', 'ArrowUp', 'ArrowDown', shift('ArrowUp'), 'x', 'u', 'j', 'y', 'k', 'p', '.', '2', 'd', 'w',
            '.', '3', '.', 'u', 'u', 'u']
VIM_COMMANDS = [':', 's', 'e', 't', ' ', 'n', 'o', 'n', 'u', 'Enter', '/', 't', 'w', 'o', 'Enter', 'n', 'n', ':', '2',
                'Enter', ':', 'w', 'Enter', ':', 'b', 'a', 'd', 'Enter', ':', 'Backspace', 'Backspace', ':', 'x',
                'Escape', 'i', 'Z', 'Escape', ':', 'h', 'e', 'l', 'p', 'Enter', '/', 'z', 'z', 'z', 'Enter', ':', 's',
                'e', 't', ' ', 'n', 'u', 'Enter', 'd', 'w', ':', 'u', 'n', 'd', 'o', 'Enter', ':', 'r', 'e', 'd', 'o',
                'Enter', ':', 'q', 'Enter', 'a', 'b', 'Backspace']
VIM_REGISTERS = ['"', 'a', 'y', 'y', 'j', '"', 'A', 'y', 'y', '"', 'a', 'P', 'G', 'k', '"', 'b', 'd', 'w', '"', 'b', 'p',
                 '2', '"', 'a', 'p', 'x', '3', '.', '"', 'c', 'x', '.', '"', 'c', 'P', ':', '1', 'Enter', 'c', 'c',
                 'n', 'e', 'w', 'Escape', 'u']
def vim(mode, framed, text, keys):
    steps = list(BASE) + [(0, dict({'op': 'prompt', 'mode': mode}, **({'presentation': 'framed'} if framed else {})))]
    steps.append(draft(text))
    # Typed keys would spawn the field glow, another layer; its records are
    # compared in the typing scenes.
    steps.append((0, {'op': 'prompt-appearance', 'weather': {'style': 'off'}}))
    return {'steps': steps, 'times': [0], 'vim': keys, 'framed': framed}
SCENES.update({
    'vim-compact': vim('vim-inline', False, VIM_TEXT, VIM_BASICS),
    'vim-full': vim('vim-full', False, VIM_LONG, VIM_ROWS),
    'vim-framed': vim('vim-inline', True, VIM_TEXT, VIM_COMMANDS),
    'vim-framed-full': vim('vim-full', True, VIM_LONG, VIM_REGISTERS),
})

# The old grapheme presentation draws each cluster's first scalar only.
SCENES['compact-grapheme-marks'] = scene((0, {'op': 'prompt', 'layout': 'grapheme'}),
                                         draft('Cafe\u0301 na\u0308ive \u4e16\u754c'))

# First-prompt input paths: a selection before the caret (tinted after the
# kernel) and a prompt-appearance cursor replacing the kernel's.
_black = [(0, c) for c in next(c for c in _first() if c['id'] == 'first-prompt-black-creme')['commands']]
_nebula = [(0, c) for c in next(c for c in _first() if c['id'] == 'first-prompt-nebula')['commands']]
SCENES['first-select-black-creme'] = {'steps': _black + [(0, {'op': 'key', 'key': 'ArrowLeft'})] * 3 +
                                      [(0, {'op': 'key', 'key': 'ArrowRight', 'shift': True})] * 2,
                                      'times': FIRST_TIMES}
SCENES['first-cursor-nebula'] = {'steps': _nebula + [(0, {'op': 'prompt-appearance',
                                                          'cursor': {'shape': 'bar', 'color': '#a3cabe', 'blinkMs': 600}})],
                                 'times': FIRST_TIMES}

# A layer: the kernel composited into a cell rectangle over an ordinary scene.
_linen = next(c for c in _first() if c['id'] == 'first-prompt-liquid-linen')['commands']
_source = dict(next(c for c in _linen if c['op'] == 'prompt-source'))
_source['layer'] = {'region': {'x': 12, 'y': 3, 'width': 56, 'height': 16}, 'alpha': {'fg': .85, 'bg': .55},
                    'frame': 'visible'}
_source['values'] = dict(_source['values'], stars=1, densityPermille=200)
SCENES['first-layer'] = scene((0, _source), draft('leave room for wonder.'), times=FIRST_TIMES)
