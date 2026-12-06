-- Wariant 2NF wypełniany z danych 3NF (schemat nf3).
SET search_path = nf2;

INSERT INTO sites
SELECT si.site_id, rg.name, rg.timezone, rg.country_code, si.name, si.latitude, si.longitude, si.installed_at
FROM nf3.sites si
JOIN nf3.regions rg ON rg.region_id = si.region_id;

INSERT INTO devices
SELECT d.device_id, d.site_id, m.vendor, m.model, m.firmware_family, m.battery_mah, d.serial, d.mac, d.ip,
       d.firmware, d.installed_at, d.last_seen, d.tags, d.config
FROM nf3.devices d
JOIN nf3.device_models m ON m.model_id = d.model_id;

INSERT INTO sensors
SELECT s.sensor_id, s.device_id, t.name, t.unit, t.min_value, t.max_value, s.channel, s.calibration, s.active
FROM nf3.sensors s
JOIN nf3.sensor_types t ON t.type_id = s.type_id;

INSERT INTO readings SELECT * FROM nf3.readings;
INSERT INTO alerts SELECT * FROM nf3.alerts;
