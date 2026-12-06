-- Zapytania scenariuszy obciążenia dla wariantu 'nf2' (2NF). Format: "-- name: <nazwa>".

-- name: last_readings
-- Ostatnie 20 pomiarów czujnika ($1 = sensor_id).
SELECT r.reading_id, r.ts, r.value, r.quality, s.type_name AS sensor_type, s.unit,
       d.serial, si.name AS site
FROM readings r
JOIN sensors s ON s.sensor_id = r.sensor_id
JOIN devices d ON d.device_id = s.device_id
JOIN sites si ON si.site_id = d.site_id
WHERE r.sensor_id = $1::int
ORDER BY r.ts DESC
LIMIT 20;

-- name: device_alerts
-- Ostatnie 20 alarmów urządzenia ($1 = device_id).
SELECT a.alert_id, a.raised_at, a.severity, a.message, a.acknowledged, s.type_name AS sensor_type, s.sensor_id
FROM alerts a
JOIN sensors s ON s.sensor_id = a.sensor_id
WHERE s.device_id = $1::int
ORDER BY a.raised_at DESC
LIMIT 20;

-- name: region_type_stats
-- Statystyki pomiarów wg regionu i typu czujnika w 7-dniowym oknie ($1 = początek okna).
SELECT si.region_name AS region, s.type_name AS sensor_type, count(*) AS readings,
       avg(r.value) AS avg_value, min(r.value) AS min_value, max(r.value) AS max_value
FROM readings r
JOIN sensors s ON s.sensor_id = r.sensor_id
JOIN devices d ON d.device_id = s.device_id
JOIN sites si ON si.site_id = d.site_id
WHERE r.ts >= $1::timestamptz AND r.ts < $1::timestamptz + interval '7 days'
GROUP BY si.region_name, s.type_name
ORDER BY readings DESC
LIMIT 20;

-- name: daily_site_average
-- Dzienne średnie wartości pomiarów w lokalizacji ($1 = site_id).
SELECT date_trunc('day', r.ts) AS day, s.type_name AS sensor_type, count(*) AS readings, avg(r.value) AS avg_value
FROM readings r
JOIN sensors s ON s.sensor_id = r.sensor_id
JOIN devices d ON d.device_id = s.device_id
WHERE d.site_id = $1::int
GROUP BY 1, 2
ORDER BY 1, 2;

-- name: alerts_per_vendor
-- Liczba alarmów o wadze co najmniej $1 wg producenta urządzeń.
SELECT d.vendor, count(*) AS alerts, count(*) FILTER (WHERE NOT a.acknowledged) AS unacknowledged
FROM alerts a
JOIN sensors s ON s.sensor_id = a.sensor_id
JOIN devices d ON d.device_id = s.device_id
WHERE a.severity >= $1::int
GROUP BY d.vendor
ORDER BY alerts DESC;

-- name: insert_reading
-- Nowy pomiar ($1 = reading_id, $2 = sensor_id, $3 = wartość).
INSERT INTO readings (reading_id, sensor_id, ts, value, quality)
VALUES ($1::bigint, $2::int, now(), $3::float8, 0);

-- name: touch_device
-- Aktualizacja czasu ostatniej aktywności urządzenia czujnika ($1 = sensor_id).
UPDATE devices SET last_seen = now()
WHERE device_id = (SELECT device_id FROM sensors WHERE sensor_id = $1::int);

-- name: check
-- Odcisk zawartości (identyczny we wszystkich wariantach).
SELECT (SELECT count(*) FROM readings) AS readings,
       (SELECT sum(value) FROM readings) AS total,
       (SELECT md5(string_agg(r.reading_id || ':' || r.sensor_id || ':' || r.value || ':' || s.type_name || ':' || si.region_name || ':' || d.serial,
                              ',' ORDER BY r.reading_id))
        FROM readings r
        JOIN sensors s ON s.sensor_id = r.sensor_id
        JOIN devices d ON d.device_id = s.device_id
        JOIN sites si ON si.site_id = d.site_id) AS readings_digest,
       (SELECT md5(string_agg(a.alert_id || ':' || a.severity || ':' || d.vendor, ',' ORDER BY a.alert_id))
        FROM alerts a
        JOIN sensors s ON s.sensor_id = a.sensor_id
        JOIN devices d ON d.device_id = s.device_id) AS alerts_digest;

-- name: cleanup
-- Usuwa pomiary utworzone przez obciążenie.
DELETE FROM readings WHERE reading_id >= {generated_base};
