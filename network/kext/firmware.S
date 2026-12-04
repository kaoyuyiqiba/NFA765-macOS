.section __TEXT,__const
.p2align 4
.globl _nfa_amss, _nfa_amss_end
_nfa_amss:
.incbin "../firmware/ath11k/WCN6855/hw2.0/amss.bin"
_nfa_amss_end:
.p2align 4
.globl _nfa_m3, _nfa_m3_end
_nfa_m3:
.incbin "../firmware/ath11k/WCN6855/hw2.0/m3.bin"
_nfa_m3_end:
.p2align 4
.globl _nfa_board2, _nfa_board2_end
_nfa_board2:
.incbin "../firmware/ath11k/WCN6855/hw2.0/board-2.bin"
_nfa_board2_end:
.p2align 4
.globl _nfa_regdb, _nfa_regdb_end
_nfa_regdb:
.incbin "../firmware/ath11k/WCN6855/hw2.0/regdb.bin"
_nfa_regdb_end:
