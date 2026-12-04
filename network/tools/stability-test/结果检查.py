"""Conservative checks for receiver throughput and sustained transfer stalls."""

def assess(doc, target_mbps=None):
    issues = []
    if doc.get('error'):
        issues.append(str(doc['error']))
    end = doc.get('end', {})
    protocol = doc.get('start', {}).get('test_start', {}).get('protocol')
    received = end.get('sum_received')
    if not isinstance(received, dict) or 'bits_per_second' not in received:
        issues.append('缺少接收端汇总，不能判断完成')
        return issues
    if protocol == 'UDP':
        sent = end.get('sum_sent', {})
        target = target_mbps or doc.get('start', {}).get('test_start', {}).get('target_bitrate', 0) / 1e6
        if target and sent.get('bits_per_second', 0) < target * 1e6 * .8:
            issues.append('实际发送速率不足设定速率的 80%，低丢包率不能代表通过')
        if received.get('lost_percent', 100) > 1:
            issues.append('UDP 接收端丢包超过 1%')
        return issues
    # Aggregate throughput can hide completely stalled parallel connections.
    streams = end.get('streams', [])
    if not streams:
        issues.append('缺少逐流接收结果，不能判断并发稳定性')
    for stream in streams:
        recv = stream.get('receiver', {})
        sock = recv.get('socket', '?')
        label = 'TCP 流 ' + str(sock)
        if 'bits_per_second' not in recv:
            issues.append(label + ' 缺少接收结果')
        elif recv['bits_per_second'] < 1e6:
            issues.append(label + ' 平均吞吐不足 1 Mbps')
        longest = current = 0
        previous_end = None
        for interval in doc.get('intervals', []):
            sample = next((s for s in interval.get('streams', []) if s.get('socket') == sock), None)
            if sample is None or sample.get('omitted'):
                current = 0
                previous_end = None
                continue
            start, finish = sample.get('start', 0), sample.get('end', 0)
            if previous_end is not None and abs(start - previous_end) > .1:
                current = 0
            if sample.get('bytes', 0) == 0:
                current += sample.get('seconds', finish - start)
                longest = max(longest, current)
            else:
                current = 0
            previous_end = finish
        if longest >= 5:
            issues.append(label + ' 连续零传输约 %.1f 秒' % longest)
    for key, label in [('sum_received', '正向'), ('sum_received_bidir_reverse', '反向')]:
        if key not in end:
            continue
        if end[key].get('bits_per_second', 0) < 1e6:
            issues.append(label + ' TCP 平均吞吐不足 1 Mbps')
        if target_mbps and end[key].get('bits_per_second', 0) < target_mbps * 1e6 * .8:
            issues.append(label + ' TCP 接收吞吐不足限速目标的 80%')
        interval_key = 'sum' if key == 'sum_received' else 'sum_bidir_reverse'
        longest = current = 0
        for interval in doc.get('intervals', []):
            data = interval.get(interval_key, {})
            if data.get('omitted'):
                continue
            if data.get('bytes', 0) == 0:
                current += data.get('seconds', 0)
                longest = max(longest, current)
            else:
                current = 0
        if longest >= 5:
            issues.append(label + ' TCP 连续零传输约 %.1f 秒' % longest)
    return issues


def worker_errors(stderr):
    """The 3.22 worker can return early while the main process still exits 0."""
    return [line for line in stderr.splitlines() if 'NFA_DIAG' in line]


def assess_bidir_performance(doc, up_baseline_mbps, down_baseline_mbps, minimum_fraction=.1):
    """Compare unlimited duplex to its measured single-direction baselines.

    This is an explicit performance criterion, not a promise of equal airtime.
    Pacing tests must not call it. The default rejects the measured 0.5.5
    7.68/859 Mbps imbalance while accepting ordinary 20/80 sharing.
    """
    issues = []
    end = doc.get('end', {})
    for key, label, baseline in [('sum_received', '上传', up_baseline_mbps),
                                 ('sum_received_bidir_reverse', '下载', down_baseline_mbps)]:
        data = end.get(key)
        if not isinstance(data, dict) or not baseline or 'bits_per_second' not in data:
            issues.append('双向' + label + '缺少吞吐或单向基线，无法比较性能')
        elif data['bits_per_second'] / 1e6 < baseline * minimum_fraction:
            issues.append('双向' + label + '吞吐低于单向基线的 %.1f%%' % (minimum_fraction * 100))
    return issues
