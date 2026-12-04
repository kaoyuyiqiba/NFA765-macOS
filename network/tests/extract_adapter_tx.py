"""Extract the actual adapter submission; substitute only allocation failure."""
import pathlib, sys
source = pathlib.Path(sys.argv[1]).read_text()
start = source.index('\nqwzmac_qwz_output(')
end = source.index('\n}\n', start) + 3
print('#include "../../adapter/internal.h"')
print('struct mbuf *nfa_test_tx_devget(char *, int, int);')
print('#define m_devget nfa_test_tx_devget')
print('int' + source[start:end])
