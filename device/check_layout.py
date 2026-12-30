"""Render the hardware menu in the host simulator after linking the EFI pair.

Only the simulator gets sample data and measurement hooks. No board image
is produced by this script. Run inside the same disposable build container.
"""
from pathlib import Path
import hashlib
import json
import os
import struct
import sys
import subprocess

root = Path('/tmp/star-menu')
os.chdir(root)
output = Path('/out/layout')
output.mkdir()
objects = list(Path('build/obj').glob('[0-9]*/View/View.o'))
preview = sys.argv[1:] == ['--preview']
if not preview:
    assert len(objects) == 1
    digest = hashlib.sha256(objects[0].read_bytes()).hexdigest()
main = Path('Sim/Main.c')
view = Path('View/View.c')
original = main.read_text()
renderer = view.read_text()

def replace(src, a, b):
    assert a in src, a
    return src.replace(a, b, 1)

def prepare():
    sample = original
    for a,b in [
        ('{1280, 800}};', '{1280, 800}, {1904, 3040}};'),
        ('"Snapdragon 865 (SM8250)"', '"Snapdragon 8 Elite Gen 5"'),
        ('"8 GB"', '"16 GB"'), ('"128 GB UFS"', '"512 GB"'),
        ('AsciiStrCopy (Info->SdCard, sizeof (Info->SdCard), "512 GB");', 'Info->SdCardUnchecked = TRUE;'),
        ('SETTINGS_CAPS Caps     = SampleCaps ();',
         'SETTINGS_CAPS Caps = {.Android=TRUE,.DeviceInfo=TRUE,.Log=TRUE};'),
        ('Language.Language = mLanguage;', 'Language.Language = mLanguage; Language.BootMode = BOOT_MODE_ANDROID;'),
        ('AsciiStrCopy (Settings.Model, sizeof (Settings.Model), "Retroid Pocket 5");',
         'AsciiStrCopy (Settings.Model, sizeof (Settings.Model), "TB323FU");'),
        ('Settings.ModelRotation      = 270;', 'Settings.ModelRotation      = 90;'),
        ('BATTERY_VIEW Battery = {.Known = TRUE, .Charging = TRUE, .Percent = 79};', 'BATTERY_VIEW Battery = {0};'),
        ('  (VOID)A, (VOID)Now;', '''  (VOID)Now;
  A->DayTheme = getenv ("FABL_DAY") != NULL;
  // Exercise both real commands on private copies, without moving the screenshot focus.
  APP Try = *A;
  if (Try.FocusItem!=ITEM_START || AppInput (&Try, INPUT_SELECT).Kind!=COMMAND_BOOT ||
      Try.Settings.BootMode!=BOOT_MODE_ANDROID) abort ();
  Try = *A;
  AppInput (&Try, INPUT_DOWN);
  if (Try.FocusItem!=ITEM_START_LINUX || AppInput (&Try, INPUT_SELECT).Kind!=COMMAND_BOOT ||
      Try.Settings.BootMode!=BOOT_MODE_LINUX || Try.Settings.BootSource!=BOOT_SOURCE_INTERNAL) abort ();
  if (getenv ("FABL_SYSTEM")) A->FocusItem = ITEM_LOG;
  if (getenv ("FABL_EDL_DIALOG")) {
    for (INT32 i=0; i<32 && A->FocusItem!=ITEM_EDL; ++i) AppInput (A, INPUT_DOWN);
    if (A->FocusItem!=ITEM_EDL) abort ();
    AppInput (A, INPUT_SELECT);
    if (A->Screen!=SCREEN_CONFIRM || A->Confirm!=CONFIRM_EDL || A->ConfirmYes) abort ();
  }'''),
        ('  AppSetCfwParts (A, mCfwParts, sizeof (mCfwParts) / sizeof (mCfwParts[0]));', '  (VOID)mCfwParts;'),
        ('if (Screen != 0 && !Full)', 'if (Screen != 0)')
    ]:
        sample = replace(sample,a,b)
    main.write_text(sample)
    hooks = replace(renderer, '    Size = FitSize (String, Size, R.W, Width);\n  }\n  TextIn (',
                    '    Size = FitSize (String, Size, R.W, Width);\n  }\n'
                    '  printf ("FIT %d %d %.2f %.1f %s\\n", R.X, R.W, Width, Size, String);\n  TextIn (')
    hooks = replace(hooks, '      SailArt (Rect (Right (Body) - ArtW, Body.Y, ArtW, Body.H));',
                    '      printf ("COLUMNS %d %d %d %d %d %d\\n", Area.X, Area.W, Card.X, Card.W, Right (Body) - ArtW, ArtW);\n'
                    '      SailArt (Rect (Right (Body) - ArtW, Body.Y, ArtW, Body.H));')
    fit = '  TextFit (Font, String, R.W, Fitted, sizeof (Fitted));'
    hooks = replace(hooks, fit, fit + '\n  if (Size == MENU_HEADING_SIZE) '
                    'printf ("HEADING %d %d %d %d %.0f %06x %d %s|%s\\n", R.X, R.Y, R.W, R.H, '
                    'StarFontPx(Size), (unsigned)Rgb, (int)RoundF(Baseline), String, Fitted);')
    card = '  RoundRect (Card, 2.3f, THEME_CARD);'
    hooks = replace(hooks, card, card + '\n  printf ("FRAME %d %d %d %d %d\\n", Card.X, Card.Y, Card.W, Card.H, RowH);')
    focus = '    RoundRect (Box, 1.7f, Background);'
    hooks = replace(hooks, focus, focus + '\n    printf ("FOCUS %d %d %d %d\\n", Box.X, Box.Y, Box.W, Box.H);')
    # Capture the final origin chosen by Line, after fitting and rounding.
    mark = '  mu_push_clip_rect (mView.Ctx, Clip);\n  Clip = mu_get_clip_rect (mView.Ctx);\n  Over = TextBounds'
    hooks = replace(hooks, mark,
                    '  printf ("POSITION %d %d %d %d %d %d %s\\n", X, W, TextX, LineW, '
                    'Align == ALIGN_CENTER, Align == ALIGN_LEFT, String);\n' + mark)
    view.write_text('#include <stdio.h>\n'+hooks)
    subprocess.run(['make','-s','-j4','FEATURES=diagnostic-menu','sim'],check=True)

def render(key, language, day, system):
    name = key+'-'+language+('-day' if day else '-night')
    if system:
        name += '-system'
    folder = output/name
    env = dict(os.environ)
    if system:
        env['FABL_SYSTEM']='1'
    if day:
        env['FABL_DAY']='1'
    run = subprocess.run(['build/sim/openabl-menu-sim','--out',str(folder),'--filter',key+'-menu',
                          '--lang',language],check=True,capture_output=True,text=True,env=env)
    (output/(name+'.log')).write_text(run.stdout+run.stderr)
    rows = [line.split(' ',5) for line in run.stdout.splitlines() if line.startswith('FIT ')]
    columns = next(tuple(map(int,line.split()[1:])) for line in run.stdout.splitlines() if line.startswith('COLUMNS '))
    x,w,c,d,s,t = columns
    assert x+w < c and c+d < s
    if key.startswith('1904'):
        assert columns == (156,1096,1330,960,2390,494), columns
    png = folder/(key+'-menu-view.png')
    width,height = struct.unpack('>II',png.read_bytes()[16:24])
    assert s+t == width-x and width > height
    assert len(rows)>=6 and rows[0][-1] == 'Snapdragon 8 Elite Gen 5', rows[:6]
    assert all(float(a[3])<=int(a[2]) and float(a[4])==13.5 for a in rows),rows[:6]
    frame = next(list(map(int,line.split()[1:])) for line in run.stdout.splitlines() if line.startswith('FRAME '))
    fx, fy, fw, fh, row_h = frame
    assert (fx, fw) == (c, d) and row_h > 0 and 0 <= fh - row_h*6 < 6, frame
    assert 0 < fy < fy+fh <= height, frame
    headers, styles = {}, {}
    for line in run.stdout.splitlines():
        if not line.startswith('HEADING '):
            continue
        _, x, y, w, h, px, rgb, baseline, names = line.split(' ',8)
        src, fitted = names.split('|')
        assert src == fitted and int(px) < int(h), line
        assert int(px) == (68 if width == 3040 else 38), line
        headers[src] = [int(v) for v in (x,y,w,h,px)]
        styles[src] = [rgb, int(baseline)]
    titles = ('启动','设置','系统','设备信息') if language=='ZhHans' else ('Boot','Settings','System','Device info')
    required = {titles[3],titles[2]} if system else {titles[3],titles[0],titles[1]}
    assert required.issubset(headers), (required,headers)
    title = headers[titles[3]]
    assert title[1]+title[3] <= fy, (name, title, frame)
    assert all(styles[k][0] == ('69549b' if day else 'd0bcff') for k in required), styles
    if not system:
        focus = next(list(map(int,line.split()[1:])) for line in run.stdout.splitlines() if line.startswith('FOCUS '))
        assert styles[titles[3]] == styles[titles[0]], styles
        assert fy == focus[1], (name, focus, frame)
    positions = {}
    for line in run.stdout.splitlines():
        if not line.startswith('POSITION '):
            continue
        fields = line.split(' ',7)
        name_on_screen = fields[-1]
        if name_on_screen not in required:
            continue
        origin, span, left, advance, centered, aligned_left = map(int, fields[1:7])
        box = headers[name_on_screen]
        if (origin, span) != (box[0], box[2]):
            continue
        if name_on_screen == titles[3]:
            assert centered and 2*origin + span == 2*c + d, line
            assert abs(2*left + advance - (2*c + d)) <= 1, line
        else:
            assert aligned_left and left == origin, line
        assert origin <= left and left+advance <= origin+span, line
        positions[name_on_screen] = [left, advance]
    assert positions.keys() == required, (name,positions)
    return {'screen':name,'headers':headers,'textPositions':positions,'logical':[width,height],'columns':columns,'socAvailable':int(rows[0][2]),
            'headingStyles':styles,'infoFrame':frame[:4],'rowHeight':row_h,
            'socNeeded':float(rows[0][3]),'valueFontUnits':float(rows[0][4]),
            'sha256':hashlib.sha256(png.read_bytes()).hexdigest()}

try:
    prepare()
    if os.getenv('FABL_EDL_DIALOG'):
        folder = output/'confirm-edl'
        subprocess.run(['build/sim/openabl-menu-sim','--out',str(folder),
                        '--filter','1904x3040-r90-menu','--lang','ZhHans'],check=True)
        raw = (folder/'1904x3040-r90-menu-view.png').read_bytes()
        assert struct.unpack('>II',raw[16:24]) == (3040,1904)
        cases = [{'screen':'confirm-edl','defaultChoice':'cancel','sha256':hashlib.sha256(raw).hexdigest()}]
    else:
        cases = [render(key,lang,day,system) for key in ['1904x3040-r90','1280x800-r0']
                 for lang in ['ZhHans','En'] for day in [False,True] for system in [False,True]]
        assert len(set(case['sha256'] for case in cases)) == len(cases)
finally:
    main.write_text(original)
    view.write_text(renderer)
    if not preview:
        assert hashlib.sha256(objects[0].read_bytes()).hexdigest()==digest
(output/'report.json').write_text(json.dumps(cases,indent=2)+'\n')
print('LAYOUT_CHECKS',len(cases),cases[0])
