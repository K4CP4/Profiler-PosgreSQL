-- Zapytania scenariuszy obciążenia dla wariantu 'nf1' (1NF). Format: "-- name: <nazwa>".

-- name: club_squad
-- Kadra klubu ($1 = club_id).
SELECT player_id, last_name, position_name, citizenship, club_name AS club, shirt_number, current_value
FROM players
WHERE club_id = $1::int
ORDER BY current_value DESC;

-- name: transfer_history
-- Historia transferów zawodnika ($1 = player_id).
SELECT transfer_date, player_name AS last_name, from_club_name AS from_club, to_club_name AS to_club,
       to_competition_name AS to_competition, fee_eur, is_loan
FROM transfers
WHERE player_id = $1::int
ORDER BY transfer_date;

-- name: spend_by_competition
-- Wydatki na transfery wg rozgrywek klubu kupującego w sezonie ($1 = sezon).
SELECT to_competition_name AS competition, count(*) AS transfers, sum(fee_eur) AS spent
FROM transfers
WHERE season = $1::int
GROUP BY to_competition_name
ORDER BY spent DESC
LIMIT 10;

-- name: top_scorers
-- Najlepsi strzelcy rozgrywek w sezonie ($1 = competition_id, $2 = sezon).
SELECT player_id, player_name AS last_name, club_name AS club, sum(goals) AS goals
FROM appearances
WHERE competition_id = $1::int AND season = $2::int
GROUP BY player_id, player_name, club_name
ORDER BY goals DESC, player_id
LIMIT 10;

-- name: value_by_country
-- Średnia wartość rynkowa aktywnych zawodników danej formacji wg obywatelstwa ($1 = formacja).
SELECT citizenship AS country, count(*) AS players, round(avg(current_value), 0) AS avg_value
FROM players
WHERE position_group = $1::text AND NOT retired
GROUP BY citizenship
ORDER BY avg_value DESC
LIMIT 10;

-- name: insert_transfer
-- Nowy transfer; dane klubu docelowego pochodzą z meczów, w których gra on jako gospodarz
-- ($1 = transfer_id, $2 = player_id, $3 = to_club_id, $4 = data, $5 = kwota).
INSERT INTO transfers (transfer_id, player_id, player_name, from_club_id, from_club_name, to_club_id,
                       to_club_name, to_competition_id, to_competition_name, transfer_date, season,
                       fee_eur, is_loan, market_value_eur)
SELECT $1::bigint, p.player_id, p.first_name || ' ' || p.last_name, p.club_id, p.club_name, $3::int,
       m.home_club_name, m.competition_id, m.competition_name, $4::date, extract(year FROM $4::date)::int,
       $5::numeric, false, p.current_value
FROM players p
CROSS JOIN (SELECT home_club_name, competition_id, competition_name
            FROM matches WHERE home_club_id = $3::int LIMIT 1) m
WHERE p.player_id = $2::int;

-- name: update_player_club
-- Zmiana klubu zawodnika; atrybuty klubu są kopiowane (denormalizacja) ($1 = player_id, $2 = club_id).
UPDATE players SET club_id = $2::int, club_name = m.home_club_name, club_country = m.home_club_country,
                   competition_id = m.competition_id, competition_name = m.competition_name,
                   joined_on = current_date, last_updated = localtimestamp
FROM (SELECT home_club_name, home_club_country, competition_id, competition_name
      FROM matches WHERE home_club_id = $2::int LIMIT 1) m
WHERE player_id = $1::int;

-- name: insert_market_value
-- Nowa wycena zawodnika ($1 = player_id, $2 = data, $3 = wartość).
INSERT INTO market_values (player_id, player_name, position_name, citizenship, valued_on, value_eur,
                           club_id, club_name)
SELECT p.player_id, p.first_name || ' ' || p.last_name, p.position_name, p.citizenship, $2::date,
       $3::numeric, p.club_id, p.club_name
FROM players p
WHERE p.player_id = $1::int
ON CONFLICT DO NOTHING;

-- name: check
-- Odcisk zawartości (identyczny we wszystkich wariantach).
SELECT (SELECT count(*) FROM appearances) AS appearances,
       (SELECT sum(goals) FROM appearances) AS goals,
       (SELECT md5(string_agg(match_id || ':' || player_id || ':' || goals || ':' || position_name || ':' || competition_name || ':' || season,
                              ',' ORDER BY match_id, player_id))
        FROM appearances) AS appearances_digest,
       (SELECT md5(string_agg(transfer_id || ':' || fee_eur || ':' || to_club_name || ':' || from_club_name, ',' ORDER BY transfer_id))
        FROM transfers) AS transfers_digest,
       (SELECT sum(value_eur) FROM market_values) AS values_total;

-- name: cleanup
-- Usuwa dane utworzone przez obciążenie (transfery oraz wyceny z 2025 r.).
DELETE FROM transfers WHERE transfer_id >= {generated_base};
DELETE FROM market_values WHERE valued_on >= DATE '2025-01-01';
