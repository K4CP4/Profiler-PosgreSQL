-- Zapytania scenariuszy obciążenia dla wariantu 'nf3' (3NF). Format: "-- name: <nazwa>".

-- name: club_squad
-- Kadra klubu ($1 = club_id).
SELECT p.player_id, p.last_name, pos.name AS position_name, co.name AS citizenship,
       c.name AS club, p.shirt_number, p.current_value
FROM players p
JOIN clubs c ON c.club_id = p.club_id
JOIN positions pos ON pos.position_id = p.position_id
JOIN countries co ON co.country_id = p.citizenship_id
WHERE p.club_id = $1::int
ORDER BY p.current_value DESC;

-- name: transfer_history
-- Historia transferów zawodnika ($1 = player_id).
SELECT t.transfer_date, p.last_name, fc.name AS from_club, tc.name AS to_club,
       comp.name AS to_competition, t.fee_eur, t.is_loan
FROM transfers t
JOIN players p ON p.player_id = t.player_id
JOIN clubs fc ON fc.club_id = t.from_club_id
JOIN clubs tc ON tc.club_id = t.to_club_id
JOIN competitions comp ON comp.competition_id = tc.competition_id
WHERE t.player_id = $1::int
ORDER BY t.transfer_date;

-- name: spend_by_competition
-- Wydatki na transfery wg rozgrywek klubu kupującego w sezonie ($1 = sezon).
SELECT comp.name AS competition, count(*) AS transfers, sum(t.fee_eur) AS spent
FROM transfers t
JOIN clubs c ON c.club_id = t.to_club_id
JOIN competitions comp ON comp.competition_id = c.competition_id
WHERE t.season = $1::int
GROUP BY comp.name
ORDER BY spent DESC
LIMIT 10;

-- name: top_scorers
-- Najlepsi strzelcy rozgrywek w sezonie ($1 = competition_id, $2 = sezon).
SELECT p.player_id, p.last_name, cl.name AS club, sum(a.goals) AS goals
FROM appearances a
JOIN matches m ON m.match_id = a.match_id
JOIN players p ON p.player_id = a.player_id
JOIN clubs cl ON cl.club_id = a.club_id
WHERE m.competition_id = $1::int AND m.season = $2::int
GROUP BY p.player_id, p.last_name, cl.name
ORDER BY goals DESC, p.player_id
LIMIT 10;

-- name: value_by_country
-- Średnia wartość rynkowa aktywnych zawodników danej formacji wg obywatelstwa ($1 = formacja).
SELECT co.name AS country, count(*) AS players, round(avg(p.current_value), 0) AS avg_value
FROM players p
JOIN positions pos ON pos.position_id = p.position_id
JOIN countries co ON co.country_id = p.citizenship_id
WHERE pos.position_group = $1::text AND NOT p.retired
GROUP BY co.name
ORDER BY avg_value DESC
LIMIT 10;

-- name: insert_transfer
-- Nowy transfer; klub źródłowy to aktualny klub zawodnika
-- ($1 = transfer_id, $2 = player_id, $3 = to_club_id, $4 = data, $5 = kwota).
INSERT INTO transfers (transfer_id, player_id, from_club_id, to_club_id, transfer_date, season,
                       fee_eur, is_loan, market_value_eur)
SELECT $1::bigint, p.player_id, p.club_id, $3::int, $4::date, extract(year FROM $4::date)::int,
       $5::numeric, false, p.current_value
FROM players p
WHERE p.player_id = $2::int;

-- name: update_player_club
-- Zmiana klubu zawodnika ($1 = player_id, $2 = club_id).
UPDATE players SET club_id = $2::int, joined_on = current_date, last_updated = localtimestamp
WHERE player_id = $1::int;

-- name: insert_market_value
-- Nowa wycena zawodnika ($1 = player_id, $2 = data, $3 = wartość).
INSERT INTO market_values (player_id, valued_on, value_eur, club_id)
SELECT p.player_id, $2::date, $3::numeric, p.club_id
FROM players p
WHERE p.player_id = $1::int
ON CONFLICT DO NOTHING;

-- name: check
-- Odcisk zawartości (identyczny we wszystkich wariantach).
SELECT (SELECT count(*) FROM appearances) AS appearances,
       (SELECT sum(goals) FROM appearances) AS goals,
       (SELECT md5(string_agg(a.match_id || ':' || a.player_id || ':' || a.goals || ':' || pos.name || ':' || comp.name || ':' || m.season,
                              ',' ORDER BY a.match_id, a.player_id))
        FROM appearances a
        JOIN matches m ON m.match_id = a.match_id
        JOIN competitions comp ON comp.competition_id = m.competition_id
        JOIN players p ON p.player_id = a.player_id
        JOIN positions pos ON pos.position_id = p.position_id) AS appearances_digest,
       (SELECT md5(string_agg(t.transfer_id || ':' || t.fee_eur || ':' || tc.name || ':' || fc.name, ',' ORDER BY t.transfer_id))
        FROM transfers t
        JOIN clubs tc ON tc.club_id = t.to_club_id
        JOIN clubs fc ON fc.club_id = t.from_club_id) AS transfers_digest,
       (SELECT sum(value_eur) FROM market_values) AS values_total;

-- name: cleanup
-- Usuwa dane utworzone przez obciążenie (transfery oraz wyceny z 2025 r.).
DELETE FROM transfers WHERE transfer_id >= {generated_base};
DELETE FROM market_values WHERE valued_on >= DATE '2025-01-01';
