<?php
// SPDX-License-Identifier: Apache-2.0
declare(strict_types=1);

/** Bounded M4 stream decoder and project-local mapping; no HTTP/serial owner. */
final class StatusBatches
{
    private string $buffer = '';
    private array $parts = [];
    private ?int $started = null;
    private ?float $first = null;
    private ?float $lastComplete = null;
    private ?float $candidateSince = null;
    private array $candidate = [];
    private bool $mapped = false;
    public array $ports = [2, 3, 4, 5, 6, 7, 8];
    public array $counters = ['frames'=>0, 'invalid'=>0, 'resync_bytes'=>0,
        'incomplete'=>0, 'complete'=>0, 'mapping_changes'=>0];

    public static function emptySlots(): array
    {
        $slots = [];
        for ($id = 1; $id <= 7; ++$id) {
            $slots['slot'.$id] = ['name'=>'1_'.$id, 'status'=>'unavailable',
                'nox'=>0.0, 'o2'=>0.0, 'temperature'=>0.0];
        }
        return $slots;
    }

    /** A reconnect invalidates partial data, but never reshuffles commissioned slots. */
    public function disconnect(): void
    {
        $this->buffer = '';
        $this->parts = [];
        $this->started = null;
        $this->candidateSince = null;
        $this->candidate = [];
    }

    /** Call with bounded reads (<=256 bytes). CRC permits bytewise resynchronization. */
    public function feed(string $chunk, float $now): array
    {
        if (strlen($chunk) > 256) { throw new InvalidArgumentException('read bound'); }
        $this->buffer .= $chunk;
        $snapshots = [];
        while (strlen($this->buffer) >= 4) {
            if (substr($this->buffer, 0, 4) !== 'L9B1') {
                $this->buffer = substr($this->buffer, 1);
                ++$this->counters['resync_bytes'];
                continue;
            }
            if (strlen($this->buffer) < 9) { break; }
            $size = ord($this->buffer[8]);
            if ($size !== 18 && $size !== 9) {
                ++$this->counters['invalid'];
                $this->buffer = substr($this->buffer, 1);
                continue;
            }
            $length = 13 + $size;
            if (strlen($this->buffer) < $length) { break; }
            $raw = substr($this->buffer, 0, 9 + $size);
            if (strrev(hash('crc32c', $raw, true)) !== substr($this->buffer, 9 + $size, 4)) {
                ++$this->counters['invalid'];
                $this->buffer = substr($this->buffer, 1);
                continue;
            }
            $this->buffer = substr($this->buffer, $length);
            $timestamp = unpack('V', substr($raw, 4, 4))[1];
            $payload = substr($raw, 9);
            $kind = ord($payload[0]);
            if (!(($kind >= 1 && $kind <= 3 && $size === 18) || ($kind === 4 && $size === 9))) {
                ++$this->counters['invalid'];
                continue;
            }
            if ($kind === 4) {
                foreach (unpack('C*', substr($payload, 1)) as $status) {
                    if (($status & 0xc0) !== 0 || ($status & 7) > 5) {
                        ++$this->counters['invalid'];
                        continue 2;
                    }
                }
            }
            ++$this->counters['frames'];
            $this->first ??= $now;
            if ($kind === 1) {
                if ($this->parts) {
                    ++$this->counters['incomplete'];
                    $this->candidateSince = null;
                }
                $this->parts = [];
                $this->started = $timestamp;
            }
            $age = ($timestamp - ($this->started ?? $timestamp)) & 0xffffffff;
            // Fixed ordered train, never carry a missing quantity into another cycle.
            if ($this->started === null || $age > 900 || $kind !== count($this->parts) + 1) {
                ++$this->counters['incomplete'];
                $this->parts = [];
                $this->started = null;
                $this->candidateSince = null;
                continue;
            }
            $this->parts[$kind] = $payload;
            if ($kind === 4) {
                $snapshots[] = $this->assemble($now);
                ++$this->counters['complete'];
                $this->parts = [];
                $this->started = null;
            }
        }
        return $snapshots;
    }

    private function assemble(float $now): array
    {
        if ($this->lastComplete !== null && $now - $this->lastComplete > 3) {
            $this->candidateSince = null;
        }
        $this->lastComplete = $now;
        $present = [];
        for ($i = 0; $i < 8; ++$i) {
            // A cold/heating NOx sensor is occupied even without usable gas values.
            if ((ord($this->parts[1][1]) & (1 << $i)) || (ord($this->parts[4][$i+1]) & 0x10)) {
                $present[] = $i + 2;
            }
        }
        if (!$this->mapped) {
            if (count($present) !== 7 || !in_array(9, $present, true)) {
                $this->candidate = [];
                $this->candidateSince = null;
            } elseif ($present !== $this->candidate || $this->candidateSince === null) {
                $this->candidate = $present;
                $this->candidateSince = $now;
            } elseif ($now - $this->candidateSince >= 30 && $now - $this->first >= 120) {
                $this->ports = $present;
                $this->mapped = true;
                ++$this->counters['mapping_changes'];
            }
        }
        $slots = self::emptySlots();
        foreach ($this->ports as $index => $port) {
            $i = $port - 2;
            $status = ord($this->parts[4][$i+1]);
            $state = $status & 7;
            $slot =& $slots['slot'.($index+1)];
            $slot['status'] = ['not-present','pre-heat','wait-for-drw','heating','operating','malfunction'][$state];
            $allValid = ($status & 8) !== 0;
            foreach ([1=>'temperature', 2=>'nox', 3=>'o2'] as $kind => $field) {
                $valid = (ord($this->parts[$kind][1]) & (1 << $i)) !== 0;
                $allValid = $allValid && $valid;
                if ($valid) {
                    $value = unpack('v', substr($this->parts[$kind], 2 + 2*$i, 2))[1];
                    if ($value >= 0x8000) { $value -= 0x10000; }
                    $slot[$field] = ($kind === 1 ? $value : max(0, $value)) / 10.0;
                }
            }
            // Existing PHP averages every numeric field of an operating slot.
            if ($state === 4 && !$allValid) { $slot['status'] = 'invalid'; }
            unset($slot);
        }
        return $slots;
    }
}
