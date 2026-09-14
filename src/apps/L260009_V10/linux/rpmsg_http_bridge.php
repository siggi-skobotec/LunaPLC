<?php
// SPDX-License-Identifier: Apache-2.0
declare(strict_types=1);
require_once __DIR__ . '/status_batches.php';

const HTTP_TIMEOUT_SECONDS = 0.5;
const STALE_SECONDS = 3.0;

function resolveDevice(string $spec): ?string
{
    $candidates = array_unique(array_merge(glob($spec) ?: [],
        glob(dirname($spec).'/ttyRPMSG*') ?: []));
    natsort($candidates);
    foreach (array_reverse($candidates) as $candidate) {
        if (@filetype($candidate) === 'char' && is_readable($candidate) && is_writable($candidate)) {
            return $candidate;
        }
    }
    return null;
}

/** Existing sps_data.php HTTP/JSON contract, deliberately unchanged. */
function publishCycle(string $url, array $slots, string $session, int $sequence, float $uptime): bool
{
    $data = ['protocol_version'=>1, 'session_id'=>$session, 'sequence'=>$sequence,
        'uptime_ms'=>(int)round($uptime * 1000),
        'controller'=>['state'=>'running', 'state_data'=>[
            'operating_mode'=>'automatic', 'active_program'=>'L260009_V10'],
            'warnings'=>[], 'errors'=>[]], 'slots'=>$slots];
    $json = json_encode($data, JSON_THROW_ON_ERROR | JSON_UNESCAPED_SLASHES | JSON_PRESERVE_ZERO_FRACTION);
    $context = stream_context_create(['http'=>['timeout'=>HTTP_TIMEOUT_SECONDS, 'ignore_errors'=>true]]);
    $response = @file_get_contents($url.'?'.http_build_query(['data'=>$json], '', '&', PHP_QUERY_RFC3986), false, $context);
    $body = is_string($response) ? json_decode($response, true) : null;
    return preg_match('#^HTTP/\S+\s+200\b#', $http_response_header[0] ?? '') === 1 &&
        is_array($body) && ($body['success'] ?? false) === true;
}

$deviceSpec = getenv('RPMSG_DEVICE') ?: '/host-dev/ttyRPMSG*';
$httpUrl = getenv('STATUS_HTTP_URL') ?: 'http://web:8080/sensorapi/sps_data.php';
$decoder = new StatusBatches();
$input = null;
$openedDevice = 'none';
$session = 'e31b-'.bin2hex(random_bytes(4));
$start = hrtime(true) / 1e9;
$nextOpen = $nextPublish = $start;
$nextDiagnostic = $start + 30;
$lastComplete = null;
$latest = StatusBatches::emptySlots();
$sequence = $published = $httpErrors = $reopens = $handshakeErrors = 0;
$stalePublications = $maxHttpMs = 0;

while (true) {
    $now = hrtime(true) / 1e9;
    if (is_resource($input) && (feof($input) || !file_exists($openedDevice))) {
        fclose($input);
        $input = null;
        $decoder->disconnect();
        $lastComplete = null;
    }
    if (!is_resource($input) && $now >= $nextOpen) {
        $nextOpen = $now + 1;
        $device = resolveDevice($deviceSpec);
        if ($device !== null) {
            exec('/bin/stty -F '.escapeshellarg($device).' raw -echo 2>/dev/null');
            $candidate = @fopen($device, 'r+b');
            if (is_resource($candidate)) {
                stream_set_blocking($candidate, false);
                if (@fwrite($candidate, "\0") !== 1 || !fflush($candidate)) {
                    ++$handshakeErrors;
                    fclose($candidate);
                } else {
                    $input = $candidate;
                    $openedDevice = $device;
                    ++$reopens;
                }
            }
        }
    }
    if (is_resource($input)) {
        $chunk = @fread($input, 256);
        if ($chunk === false) {
            fclose($input);
            $input = null;
            $decoder->disconnect();
            $lastComplete = null;
        } elseif ($chunk !== '') {
            foreach ($decoder->feed($chunk, $now) as $slots) {
                $latest = $slots;
                $lastComplete = $now;
            }
        }
    }
    // Decouple HTTP from RX: bounded latest-state cache, at most one publish/s.
    if ($now >= $nextPublish) {
        $nextPublish = $now + 1;
        $stale = $lastComplete === null || $now - $lastComplete > STALE_SECONDS;
        if ($stale) { ++$stalePublications; }
        $before = hrtime(true);
        if (publishCycle($httpUrl, $stale ? StatusBatches::emptySlots() : $latest,
                $session, ++$sequence, $now - $start)) { ++$published; }
        else { ++$httpErrors; }
        $maxHttpMs = max($maxHttpMs, (int)round((hrtime(true)-$before)/1e6));
    }
    if ($now >= $nextDiagnostic) {
        $nextDiagnostic = $now + 30;
        echo 'status-bridge '.json_encode(['version'=>2, 'rx'=>$decoder->counters,
            'published'=>$published, 'http_error'=>$httpErrors,
            'stale_publications'=>$stalePublications, 'reopen'=>$reopens,
            'handshake_error'=>$handshakeErrors, 'max_http_ms'=>$maxHttpMs,
            'age_ms'=>$lastComplete === null ? null : (int)round(($now-$lastComplete)*1000),
            'slot_ports'=>$decoder->ports, 'device'=>$openedDevice], JSON_THROW_ON_ERROR)."\n";
        fflush(STDOUT);
    }
    usleep(10000);
}
