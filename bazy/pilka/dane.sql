-- Generator danych (schemat nf3): kluby, zawodnicy, transfery, mecze i występy.
-- Pierwsze wiersze faktów pokrywają kolejne kluby, pozycje i kraje, żeby wariant płaski (1NF),
-- który nie ma osobnych tabel słownikowych, zawierał komplet danych.
SET search_path = nf3;

INSERT INTO countries
SELECT g, n, c FROM unnest(
  ARRAY['England','Spain','Germany','Italy','France','Netherlands','Portugal','Belgium','Poland','Brazil',
        'Argentina','Croatia','Serbia','Turkey','Denmark','Sweden','Norway','Switzerland','Austria','Scotland'],
  ARRAY['UEFA','UEFA','UEFA','UEFA','UEFA','UEFA','UEFA','UEFA','UEFA','CONMEBOL',
        'CONMEBOL','UEFA','UEFA','UEFA','UEFA','UEFA','UEFA','UEFA','UEFA','UEFA'])
  WITH ORDINALITY AS t(n, c, g);

INSERT INTO positions VALUES
 (1,'Goalkeeper','Goalkeeper'),(2,'Centre-Back','Defender'),(3,'Left-Back','Defender'),(4,'Right-Back','Defender'),
 (5,'Defensive Midfield','Midfield'),(6,'Central Midfield','Midfield'),(7,'Attacking Midfield','Midfield'),
 (8,'Left Midfield','Midfield'),(9,'Right Midfield','Midfield'),(10,'Left Winger','Attack'),
 (11,'Right Winger','Attack'),(12,'Second Striker','Attack'),(13,'Centre-Forward','Attack'),
 (14,'Sweeper','Defender'),(15,'Wing-Back','Defender');

INSERT INTO agents
SELECT g, 'Agent ' || g, (ARRAY['Gestifute','Stellar','CAA Base','Wasserman','Roof','Unique Sports','ProStar'])[1 + g % 7]
FROM generate_series(1, {agents}) g;

INSERT INTO referees
SELECT g, 'Referee ' || g, 1 + floor(random() * {countries})::int,
       date '1965-01-01' + floor(random() * 5000)::int
FROM generate_series(1, {referees}) g;

INSERT INTO competitions
SELECT g, (ARRAY['Premier League','La Liga','Bundesliga','Serie A','Ligue 1','Eredivisie','Primeira Liga','Pro League',
                 'Ekstraklasa','Serie A BR'])[1 + (g - 1) % 10] || CASE WHEN g > 10 THEN ' 2' ELSE '' END,
       1 + (g - 1) % 10, CASE WHEN g > 10 THEN 2 ELSE 1 END,
       'league', 18 + (g % 3) * 2, true
FROM generate_series(1, {competitions}) g;

INSERT INTO stadiums
SELECT g, 'Stadium ' || g, (ARRAY['London','Madrid','Berlin','Milan','Paris','Amsterdam','Lisbon','Brussels','Warsaw','Sao Paulo'])[1 + g % 10],
       1 + g % {countries}, 8000 + floor(random() * 70000)::int, (1900 + floor(random() * 120))::int,
       (ARRAY['grass','hybrid','artificial'])[1 + floor(random() * 3)::int], random() < 0.3
FROM generate_series(1, {clubs}) g;

INSERT INTO clubs
SELECT g, 'FC ' || (ARRAY['Union','United','City','Rovers','Athletic','Sporting','Dynamo','Real'])[1 + floor(random() * 8)::int] || ' ' || g,
       'FC' || g, 1 + (g - 1) % {countries}, 1 + (g - 1) % {competitions}, g,
       (1880 + floor(random() * 130))::int, 22 + floor(random() * 10)::int,
       round((22 + random() * 6)::numeric, 1), floor(random() * 15)::int, floor(random() * 8)::int,
       round(((random() - 0.5) * 200000000)::numeric, 2),
       'Coach ' || g, date '2015-01-01' + floor(random() * 3500)::int,
       CASE WHEN random() < 0.2 THEN NULL ELSE 'https://club' || g || '.example.com' END,
       (ARRAY['red','blue','white','black','green','yellow'])[1 + floor(random() * 6)::int],
       timestamp '2024-01-01' + floor(random() * 365 * 86400) * interval '1 second'
FROM generate_series(1, {clubs}) g;

INSERT INTO players
SELECT g,
       (ARRAY['Adam','Piotr','Lucas','Marco','Jan','Pedro','Luka','Ivan','Karim','Erling','Robert','Sergio','Luis','Mateo','Jonas'])[1 + floor(random() * 15)::int],
       (ARRAY['Silva','Novak','Rossi','Muller','Garcia','Santos','Petrov','Kowalski','Fernandez','Jensen','Costa','Dupont','Horvat','Larsen','Meyer'])[1 + floor(random() * 15)::int] || ' ' || g,
       date '1985-01-01' + floor(random() * 6500)::int,
       (ARRAY['London','Madrid','Berlin','Milan','Paris','Lisbon','Warsaw','Zagreb','Oslo','Vienna'])[1 + floor(random() * 10)::int],
       CASE WHEN g <= {countries} THEN g ELSE 1 + floor(random() * {countries})::int END,
       CASE WHEN g <= 15 THEN g ELSE 1 + floor(random() * 15)::int END,
       1 + (g - 1) % {clubs},
       CASE WHEN random() < 0.3 THEN NULL ELSE 1 + floor(random() * {agents})::int END,
       (165 + floor(random() * 35))::int,
       (ARRAY['right','left','both'])[1 + floor(random() * 3)::int],
       CASE WHEN random() < 0.1 THEN NULL ELSE (1 + floor(random() * 99))::int END,
       CASE WHEN random() < 0.15 THEN NULL ELSE date '2025-06-30' + floor(random() * 1500)::int END,
       random() < 0.05, random() < 0.03,
       round((50000 + random() * random() * random() * 180000000)::numeric, 2),
       0, CASE WHEN random() < 0.4 THEN NULL ELSE 'https://social.example.com/p' || g END,
       'https://img.example.com/players/' || g || '.jpg',
       date '2015-01-01' + floor(random() * 3800)::int,
       CASE WHEN random() < 0.5 THEN NULL ELSE (ARRAY['Nike','Adidas','Puma','New Balance'])[1 + floor(random() * 4)::int] END,
       timestamp '2024-01-01' + floor(random() * 365 * 86400) * interval '1 second'
FROM generate_series(1, {players}) g;
UPDATE players SET highest_value = round((current_value * (1 + random() * 1.5))::numeric, 2);

INSERT INTO market_values
SELECT p.player_id, date '2018-01-01' + k * 365 + (p.player_id % 300)::int,
       round((p.current_value * (0.3 + random() * 1.2))::numeric, 2), p.club_id
FROM players p CROSS JOIN generate_series(0, 5) k;

INSERT INTO transfers
SELECT g, 1 + floor(random() * {players})::int, 1 + floor(random() * {clubs})::int, 1 + floor(random() * {clubs})::int,
       d, extract(year FROM d)::int,
       CASE WHEN random() < 0.2 THEN 0 ELSE round((random() * random() * 100000000)::numeric, 0) END,
       random() < 0.1, round((100000 + random() * random() * 120000000)::numeric, 0)
FROM (SELECT g, date '2015-07-01' + floor(random() * 3650)::int AS d FROM generate_series(1, {transfers}) g) x;

INSERT INTO matches
SELECT x.g, c.competition_id, x.season, (1 + floor(random() * 34))::int,
       make_date(x.season, 8, 1) + floor(random() * 300)::int,
       x.home, 1 + (x.home + floor(random() * ({clubs} - 1))::int) % {clubs},
       floor(random() * random() * 5)::int, floor(random() * random() * 4)::int,
       c.stadium_id, 1 + floor(random() * {referees})::int,
       floor(s.capacity * (0.4 + random() * 0.6))::int
FROM (SELECT g, (2015 + floor(random() * 10))::int AS season,
             CASE WHEN g <= {clubs} THEN g ELSE 1 + floor(random() * {clubs})::int END AS home
      FROM generate_series(1, {matches}) g) x
JOIN clubs c ON c.club_id = x.home
JOIN stadiums s ON s.stadium_id = c.stadium_id;

INSERT INTO appearances
SELECT m.match_id, p.player_id, p.club_id,
       floor(random() * random() * 3)::int, floor(random() * random() * 3)::int,
       (1 + floor(random() * 90))::int, (random() < 0.15)::int, (random() < 0.01)::int
FROM matches m
CROSS JOIN generate_series(0, 4) k
JOIN players p ON p.player_id = 1 + ((m.match_id * 7919 + k * ({players} / 5)) % {players});
