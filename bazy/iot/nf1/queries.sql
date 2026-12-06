-- Zapytania scenariuszy obciążenia dla wariantu 'nf1' (1NF). Format: "-- name: <nazwa>".

-- name: last_readings
-- Ostatnie 20 pomiarów czujnika ($1 = sensor_id).
SELECT reading_id, ts, value, quality, type_name AS sensor_type, unit, device_serial AS serial, site_name AS site
FROM readings
WHERE sensor_id = $1::int
ORDER BY ts DESC
LIMIT 20;

-- name: device_alerts
-- Ostatnie 20 alarmów urządzenia ($1 = device_id).
SELECT alert_id, raised_at, severity, message, acknowledged, type_name AS sensor_type, sensor_id
FROM alerts
WHERE device_id = $1::int
ORDER BY raised_at DESC
LIMIT 20;

-- name: region_type_stats
-- Statystyki pomiarów wg regionu i typu czujnika w 7-dniowym oknie ($1 = początek okna).
SELECT region_name AS region, type_name AS sensor_type, count(*) AS readings,
       avg(value) AS avg_value, min(value) AS min_value, max(value) AS max_value
FROM readings
WHERE ts >= $1::timestamptz AND ts < $1::timestamptz + interval '7 days'
GROUP BY region_name, type_name
ORDER BY readings DESC
LIMIT 20;

-- name: daily_site_average
-- Dzienne średnie wartości pomiarów w lokalizacji ($1 = site_id).
SELECT date_trunc('day', ts) AS day, type_name AS sensor_type, count(*) AS readings, avg(value) AS avg_value
FROM readings
WHERE site_id = $1::int
GROUP BY 1, 2
ORDER BY 1, 2;

-- name: alerts_per_vendor
-- Liczba alarmów o wadze co najmniej $1 wg producenta urządzeń.
SELECT vendor, count(*) AS alerts, count(*) FILTER (WHERE NOT acknowledged) AS unacknowledged
FROM alerts
WHERE severity >= $1::int
GROUP BY vendor
ORDER BY alerts DESC;

-- name: insert_reading
-- Nowy pomiar; dane czujnika, urządzenia i lokalizacji są kopiowane z istniejącego pomiaru
-- ($1 = reading_id, $2 = sensor_id, $3 = wartość).
INSERT INTO readings (reading_id, ts, value, quality, sensor_id, sensor_channel, sensor_active, type_name,
                      unit, device_id, device_serial, vendor, model, firmware, site_id, site_name,
                      region_name, timezone)
SELECT $1::bigint, now(), $3::float8, 0, r.sensor_id, r.sensor_channel, r.sensor_active, r.type_name,
       r.unit, r.device_id, r.device_serial, r.vendor, r.model, r.firmware, r.site_id, r.site_name,
       r.region_name, r.timezone
FROM (SELECT * FROM readings WHERE sensor_id = $2::int LIMIT 1) r;

-- name: touch_device
-- Aktualizacja czasu ostatniej aktywności urządzenia czujnika ($1 = sensor_id).
UPDATE devices SET last_seen = now()
WHERE device_id = (SELECT device_id FROM readings WHERE sensor_id = $1::int LIMIT 1);

-- name: check
-- Odcisk zawartości (identyczny we wszystkich wariantach).
SELECT (SELECT count(*) FROM readings) AS readings,
       (SELECT sum(value) FROM readings) AS total,
       (SELECT md5(string_agg(reading_id || ':' || sensor_id || ':' || value || ':' || type_name || ':' || region_name || ':' || device_serial,
                              ',' ORDER BY reading_id))
        FROM readings) AS readings_digest,
       (SELECT md5(string_agg(alert_id || ':' || severity || ':' || vendor, ',' ORDER BY alert_id))
        FROM alerts) AS alerts_digest;

-- name: cleanup
-- Usuwa pomiary utworzone przez obciążenie.
DELETE FROM readings WHERE reading_id >= {generated_base};
