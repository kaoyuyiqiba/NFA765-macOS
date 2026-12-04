"""Compile the production native output and queue lifetime boundaries in userspace."""
import pathlib, sys
source = pathlib.Path(sys.argv[1]).read_text()
for name in ('createOutputQueue', 'stopTxQueue', 'outputPacket', 'frontEvent'):
    start = source.index('\nQwzAirport::' + name + '(')
    start = source.rfind('\n', 0, start - 1) + 1
    end = source.index('\n}\n', start) + 3
    print(source[start:end])
