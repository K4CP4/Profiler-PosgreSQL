-- Wariant 2NF wypełniany z danych 3NF (schemat nf3).
SET search_path = nf2;

INSERT INTO clubs
SELECT c.club_id, c.name, c.short_name, co.name, c.competition_id, comp.name, comp.tier,
       s.name, s.city, s.capacity, c.founded_year, c.squad_size, c.average_age, c.foreigners_count,
       c.national_team_players, c.net_transfer_record, c.coach_name, c.coach_since, c.website,
       c.primary_color, c.last_updated
FROM nf3.clubs c
JOIN nf3.countries co ON co.country_id = c.country_id
JOIN nf3.competitions comp ON comp.competition_id = c.competition_id
JOIN nf3.stadiums s ON s.stadium_id = c.stadium_id;

INSERT INTO players
SELECT p.player_id, p.first_name, p.last_name, p.birth_date, p.birth_city, co.name, pos.name,
       pos.position_group, p.club_id, ag.name, ag.agency, p.height_cm, p.foot, p.shirt_number,
       p.contract_until, p.on_loan, p.retired, p.current_value, p.highest_value, p.social_media_url,
       p.image_url, p.joined_on, p.outfitter, p.last_updated
FROM nf3.players p
JOIN nf3.countries co ON co.country_id = p.citizenship_id
JOIN nf3.positions pos ON pos.position_id = p.position_id
LEFT JOIN nf3.agents ag ON ag.agent_id = p.agent_id;

INSERT INTO market_values SELECT * FROM nf3.market_values;
INSERT INTO transfers SELECT * FROM nf3.transfers;

INSERT INTO matches
SELECT m.match_id, m.competition_id, comp.name, m.season, m.round_no, m.match_date, m.home_club_id,
       m.away_club_id, m.home_goals, m.away_goals, s.name, r.name, m.attendance
FROM nf3.matches m
JOIN nf3.competitions comp ON comp.competition_id = m.competition_id
JOIN nf3.stadiums s ON s.stadium_id = m.stadium_id
JOIN nf3.referees r ON r.referee_id = m.referee_id;

INSERT INTO appearances SELECT * FROM nf3.appearances;
