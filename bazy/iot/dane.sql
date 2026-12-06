-- Generator danych (schemat nf3). Pierwsze pomiary pokrywają kolejne czujniki, żeby wariant płaski
-- (1NF) zawierał komplet danych o czujnikach i urządzeniach.
SET search_path = nf3;

INSERT INTO regions
SELECT g, n, tz, cc FROM unnest(
  ARRAY['North','South','East','West','Central','Coastal','Highlands','Island','Urban','Industrial'],
  ARRAY['Europe/Warsaw','Europe/Berlin','Europe/Paris','Europe/London','Europe/Rome','Europe/Madrid','Europe/Oslo','Atlantic/Reykjavik','Europe/Vienna','Europe/Prague'],
  ARRAY['PL','DE','FR','GB','IT','ES','NO','IS','AT','CZ'])
  WITH ORDINALITY AS t(n, tz, cc, g);

INSERT INTO sites
SELECT g, 1 + (g - 1) % {regions}, 'Site ' || g,
       round((40 + random() * 25)::numeric, 5)::float8, round((-5 + random() * 35)::numeric, 5)::float8,
       timestamptz '2022-01-01 00:00:00+00' + floor(random() * 700) * interval '1 day'
FROM generate_series(1, {sites}) g;

INSERT INTO device_models
SELECT g, (ARRAY['Bosch','Sensirion','Honeywell','Texas Instruments'])[1 + (g - 1) % 4],
       'Model-' || lpad(g::text, 3, '0'), (ARRAY['fw-a','fw-b','fw-c'])[1 + (g - 1) % 3],
       CASE WHEN g % 4 = 0 THEN NULL ELSE 500 + g * 100 END
FROM generate_series(1, {models}) g;

INSERT INTO sensor_types VALUES
 (1,'temperature','C',-40,85),(2,'humidity','%',0,100),(3,'pressure','hPa',300,1100),(4,'co2','ppm',0,5000),
 (5,'pm25','ug/m3',0,500),(6,'noise','dB',20,130),(7,'light','lux',0,100000),(8,'voltage','V',0,60);

INSERT INTO devices
SELECT g, 1 + (g - 1) % {sites}, 1 + (g - 1) % {models}, 'SN-' || lpad(g::text, 8, '0'),
       ('02:00:00:' || lpad(to_hex((g >> 16) & 255), 2, '0') || ':' || lpad(to_hex((g >> 8) & 255), 2, '0') || ':' || lpad(to_hex(g & 255), 2, '0'))::macaddr,
       ('10.' || ((g >> 16) & 255) || '.' || ((g >> 8) & 255) || '.' || (g & 255))::inet,
       'v' || (1 + g % 3) || '.' || (g % 10) || '.' || (g % 7),
       timestamptz '2022-01-01 00:00:00+00' + floor(random() * 700) * interval '1 day',
       timestamptz '2024-01-30 00:00:00+00',
       ARRAY[(ARRAY['indoor','outdoor'])[1 + g % 2], (ARRAY['battery','mains','solar'])[1 + g % 3]],
       jsonb_build_object('interval_s', (ARRAY[10, 30, 60])[1 + g % 3], 'mode', 'normal',
                          'thresholds', jsonb_build_object('low', round((random() * 10)::numeric, 2), 'high', round((60 + random() * 30)::numeric, 2)))
FROM generate_series(1, {devices}) g;

-- Trzy czujniki na urządzenie: device_id rośnie razem z sensor_id.
INSERT INTO sensors
SELECT g, (g - 1) / 3 + 1, 1 + (g - 1) % {sensor_types}, 1 + (g - 1) % 3,
       jsonb_build_object('offset', round((random() - 0.5)::numeric, 3), 'gain', round((0.95 + random() * 0.1)::numeric, 3)),
       random() < 0.95
FROM generate_series(1, {sensors}) g;

INSERT INTO readings
SELECT g, CASE WHEN g <= {sensors} THEN g ELSE 1 + floor(random() * {sensors})::int END,
       timestamptz '2024-01-01 00:00:00+00' + floor(random() * 30 * 86400) * interval '1 second',
       random() * 100, floor(random() * 4)::int
FROM generate_series(1, {readings}) g;

INSERT INTO alerts
SELECT g, 1 + floor(random() * {sensors})::int,
       timestamptz '2024-01-01 00:00:00+00' + floor(random() * 30 * 86400) * interval '1 second',
       1 + floor(random() * 5)::int,
       (ARRAY['Threshold exceeded','Sensor offline','Battery low','Calibration drift','Signal lost'])[1 + floor(random() * 5)::int],
       random() < 0.6
FROM generate_series(1, {alerts}) g;
