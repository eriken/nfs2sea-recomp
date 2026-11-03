"""Read a CUE data track into a temporary ISO, using only the standard library."""
from contextlib import contextmanager
from pathlib import Path, PureWindowsPath
import re
import tempfile

# Sector size and location of the 2048-byte filesystem payload.
MODES = {'MODE1/2048': (2048, 0), 'MODE1/2352': (2352, 16),
         'MODE2/2048': (2048, 0), 'MODE2/2352': (2352, 24), 'MODE2/2336': (2336, 8)}
SYNC = b'\x00' + b'\xff' * 10 + b'\x00'


def frames(value):
    match = re.fullmatch(r'(\d+):(\d{2}):(\d{2})', value)
    if not match:
        raise ValueError('Invalid CUE track time: ' + value)
    minute, second, frame = map(int, match.groups())
    if second >= 60 or frame >= 75:
        raise ValueError('Invalid CUE track time: ' + value)
    return (minute * 60 + second) * 75 + frame


def data_track(cue):
    try:
        text = cue.read_text(encoding='utf-8-sig')
    except UnicodeDecodeError:
        text = cue.read_text(encoding='cp1252')
    tracks, file, track = [], None, None
    metadata = {'REM', 'TITLE', 'PERFORMER', 'SONGWRITER', 'CATALOG', 'ISRC',
                'FLAGS', 'CDTEXTFILE', 'PREGAP', 'POSTGAP'}
    for number, line in enumerate(text.splitlines(), 1):
        line = line.strip()
        if not line or line.startswith((';', '//')):
            continue
        command = line.split()[0].upper()
        if command == 'FILE':
            match = re.fullmatch(r'FILE\s+(?:"([^"]+)"|(\S+))\s+(\w+)', line, re.I)
            if not match:
                raise ValueError(f'Invalid FILE entry on CUE line {number}.')
            name = (match[1] or match[2]).replace('\\', '/')
            if Path(name).is_absolute() or PureWindowsPath(name).drive or '..' in Path(name).parts:
                raise ValueError('Keep the CUE and its track files together; use relative track paths.')
            file, track = (name, match[3].upper()), None
        elif command == 'TRACK':
            match = re.fullmatch(r'TRACK\s+(\d+)\s+(\S+)', line, re.I)
            if not match or not file:
                raise ValueError(f'Invalid TRACK entry on CUE line {number}.')
            if not 1 <= int(match[1]) <= 99 or (tracks and int(match[1]) <= tracks[-1]['number']):
                raise ValueError('CUE track numbers must be increasing, from 1 to 99.')
            track = dict(file=file, mode=match[2].upper(), number=int(match[1]), indices={})
            tracks.append(track)
        elif command == 'INDEX':
            match = re.fullmatch(r'INDEX\s+(\d+)\s+(\S+)', line, re.I)
            if not match or track is None:
                raise ValueError(f'Invalid INDEX entry on CUE line {number}.')
            index, offset = int(match[1]), frames(match[2])
            if index in track['indices']:
                raise ValueError('Duplicate CUE track index.')
            track['indices'][index] = offset
        elif command not in metadata:
            raise ValueError(f'Unsupported CUE command on line {number}: {command}.')
    data = [t for t in tracks if t['mode'] != 'AUDIO']
    if len(data) != 1 or data[0]['mode'] not in MODES:
        raise ValueError('Choose a CUE with one MODE1 or MODE2 Form 1 data track.')
    selected = data[0]
    if selected['file'][1] != 'BINARY' or 1 not in selected['indices']:
        raise ValueError('The CUE data track needs a BINARY file and INDEX 01.')
    siblings = [t for t in tracks if t['file'] == selected['file']]
    if siblings[0] is not selected:
        raise ValueError('Data following audio in the same BIN file is not supported.')
    size, offset = MODES[selected['mode']]
    if len(siblings) > 1 and size != 2352:
        raise ValueError('Mixed data/audio in one BIN requires 2352-byte sectors.')
    start = selected['indices'][1]
    if selected['indices'].get(0, start) > start:
        raise ValueError('CUE pregap must precede INDEX 01.')
    end = None
    if len(siblings) > 1:
        following = siblings[1]['indices']
        end = following.get(0, following.get(1))
        if end is None or end <= start:
            raise ValueError('The following CUE track has an invalid start time.')
    path = cue.parent / selected['file'][0]
    if not path.is_file():
        # Disc dumps commonly differ only in filename capitalization.
        matches = [p for p in path.parent.iterdir() if p.name.casefold() == path.name.casefold()] if path.parent.is_dir() else []
        if len(matches) != 1 or not matches[0].is_file():
            raise ValueError('Missing CUE data file: ' + selected['file'][0])
        path = matches[0]
    length = path.stat().st_size
    if length % size or (end is not None and end * size > length):
        raise ValueError('The BIN file is truncated or its track lengths do not match the CUE.')
    count = (end if end is not None else length // size) - start
    if count <= 16:
        raise ValueError('The CUE data track is empty or too short.')
    return path, selected['mode'], start, count


def convert_cue(cue, output):
    path, mode, start, count = data_track(cue)
    size, offset = MODES[mode]
    with path.open('rb') as source, output.open('xb') as destination:
        source.seek(start * size)
        remaining = count
        while remaining:
            sectors = min(remaining, 256)
            block = source.read(size * sectors)
            if len(block) != size * sectors:
                raise ValueError('The BIN file ended before its data track was complete.')
            payloads = []
            for position in range(0, len(block), size):
                sector = block[position:position + size]
                if size == 2352:
                    expected_mode = 1 if mode.startswith('MODE1') else 2
                    if sector[:12] != SYNC or sector[15] != expected_mode:
                        raise ValueError('The BIN sector format does not match its CUE track.')
                if mode.startswith('MODE2') and size != 2048:
                    header = sector[offset - 8:offset]
                    if header[:4] != header[4:] or header[2] & 0x20:
                        raise ValueError('MODE2 Form 2 or malformed sectors cannot be imported as a game filesystem.')
                payloads.append(sector[offset:offset + 2048])
            destination.write(b''.join(payloads))
            remaining -= sectors
    with output.open('rb') as stream:
        stream.seek(16 * 2048)
        descriptor = stream.read(7)
    if descriptor[1:6] != b'CD001' or descriptor[6:7] != b'\x01':
        raise ValueError('The CUE data track does not contain an ISO 9660 filesystem.')


@contextmanager
def open_disc_image(image, cache_root, status):
    """Yield an ISO path; converted game material exists only in private temp storage."""
    extension = image.suffix.lower()
    if extension == '.iso':
        yield image
        return
    if extension == '.bin':
        cues = [p for p in image.parent.iterdir() if p.suffix.lower() == '.cue' and p.stem.casefold() == image.stem.casefold()]
        if len(cues) != 1:
            raise ValueError('Select the .cue file that describes this BIN image.')
        image = cues[0]
        extension = '.cue'
    if extension != '.cue':
        raise ValueError('Choose an ISO or CUE/BIN disc image.')
    status('Reading the data track from your CUE/BIN image…')
    with tempfile.TemporaryDirectory(prefix='disc-import-', dir=cache_root) as temporary:
        iso = Path(temporary) / 'disc.iso'
        convert_cue(image, iso)
        yield iso
