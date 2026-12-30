"""Native TB323FU two-choice menu in the disposable v0.1 tree."""
from pathlib import Path

if Path.cwd()!=Path('/tmp/star-menu'):
    raise RuntimeError('not the staged menu')


def patch(name, changes):
    path = Path('Ui',name)
    src = path.read_text()
    for old,new in changes:
        if src.count(old)!=1:
            raise ValueError(name+' changed at '+old[:50])
        src = src.replace(old,new)
    path.write_text(src)


patch('Ui.h',[('  ITEM_START,\n','  ITEM_START,\n  ITEM_START_LINUX,\n')])
patch('App.c',[
    ('  ADD_ITEM (ITEM_START);','  ADD_ITEM (ITEM_START);\n  ADD_ITEM (ITEM_START_LINUX);'),
    ('''  // Without Android support the row stays visible, read-only, so it's
  // clear where the choice went.
  ADD_ITEM (ITEM_BOOT_MODE);
''',''),
    ('''  case ITEM_START:
    View->Icon     = ICON_PLAY;''','''  case ITEM_START_LINUX:
    View->Icon     = ICON_PLAY;
    View->Tone     = TONE_PRIMARY;
    View->Trailing = TRAILING_NONE;
    View->Label    = gStrings->StartLinux;
    break;
  case ITEM_START:
    View->Icon     = ICON_PLAY;'''),
    ('''  case ITEM_START:
    return BeginBoot (A);''','''  case ITEM_START:
    Settings->BootMode = BOOT_MODE_ANDROID;
    return BeginBoot (A);
  case ITEM_START_LINUX:
    Settings->BootMode = BOOT_MODE_LINUX;
    Settings->BootSource = BOOT_SOURCE_INTERNAL;
    return BeginBoot (A);'''),
])
