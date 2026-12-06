-- Wariant 1NF wypełniany z danych 3NF (schemat nf3).
SET search_path = nf1;

INSERT INTO devices
SELECT d.device_id, d.serial, d.mac, d.ip, d.firmware, d.installed_at, d.last_seen, d.tags, d.config,
       m.vendor, m.model, m.firmware_family, d.site_id, si.name, rg.name, rg.timezone, si.latitude, si.longitude
FROM nf3.devices d
JOIN nf3.device_models m ON m.model_id = d.model_id
JOIN nf3.sites si ON si.site_id = d.site_id
JOIN nf3.regions rg ON rg.region_id = si.region_id;

INSERT INTO readings
SELECT r.reading_id, r.ts, r.value, r.quality, r.sensor_id, s.channel, s.active, t.name, t.unit,
       d.device_id, d.serial, m.vendor, m.model, d.firmware, si.site_id, si.name, rg.name, rg.timezone
FROM nf3.readings r
JOIN nf3.sensors s ON s.sensor_id = r.sensor_id
JOIN nf3.sensor_types t ON t.type_id = s.type_id
JOIN nf3.devices d ON d.device_id = s.device_id
JOIN nf3.device_models m ON m.model_id = d.model_id
JOIN nf3.sites si ON si.site_id = d.site_id
JOIN nf3.regions rg ON rg.region_id = si.region_id;

INSERT INTO alerts
SELECT a.alert_id, a.raised_at, a.severity, a.message, a.acknowledged, a.sensor_id, t.name, t.unit,
       d.device_id, m.vendor, m.model, si.site_id, si.name, rg.name
FROM nf3.alerts a
JOIN nf3.sensors s ON s.sensor_id = a.sensor_id
JOIN nf3.sensor_types t ON t.type_id = s.type_id
JOIN nf3.devices d ON d.device_id = s.device_id
JOIN nf3.device_models m ON m.model_id = d.model_id
JOIN nf3.sites si ON si.site_id = d.site_id
JOIN nf3.regions rg ON rg.region_id = si.region_id;
