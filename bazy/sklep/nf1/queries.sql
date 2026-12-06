-- Zapytania scenariuszy obciążenia dla wariantu 'nf1' (1NF).
-- Format: "-- name: <nazwa>" rozpoczyna zapytanie; parametry pozycyjne $1, $2, ...

-- name: join_read
-- Szczegóły zamówienia wraz z pozycjami ($1 = order_id).
SELECT order_id, order_date, order_status, customer_first_name, customer_last_name,
       line_no, product_name, product_category, quantity, unit_price
FROM sales
WHERE order_id = $1::bigint
ORDER BY line_no;

-- name: analytical
-- Przychód wg kategorii i kraju w 90-dniowym oknie czasowym ($1 = początek okna).
SELECT product_category AS category, customer_country AS country,
       count(DISTINCT order_id) AS orders, sum(quantity * unit_price) AS revenue
FROM sales
WHERE order_date >= $1::timestamp AND order_date < $1::timestamp + interval '90 days'
GROUP BY product_category, customer_country
ORDER BY revenue DESC
LIMIT 20;

-- name: analytical_monthly
-- Miesięczny przychód dla jednej kategorii ($1 = nazwa kategorii).
SELECT date_trunc('month', order_date) AS month,
       count(DISTINCT order_id) AS orders, sum(quantity * unit_price) AS revenue
FROM sales
WHERE product_category = $1::text
GROUP BY 1
ORDER BY 1;

-- name: analytical_top_customers
-- Dziesięciu klientów z największymi wydatkami w kraju w ciągu roku ($1 = kraj, $2 = początek okna).
SELECT customer_id, customer_last_name, sum(quantity * unit_price) AS spent
FROM sales
WHERE customer_country = $1::text
  AND order_date >= $2::timestamp AND order_date < $2::timestamp + interval '365 days'
GROUP BY customer_id, customer_last_name
ORDER BY spent DESC
LIMIT 10;

-- name: insert_line
-- Pozycja nowego zamówienia. Dane klienta i produktu są kopiowane z istniejących wierszy.
-- ($1 = order_id, $2 = line_no, $3 = product_id, $4 = ilość, $5 = customer_id)
INSERT INTO sales (order_id, line_no, order_date, order_status,
                   customer_id, customer_first_name, customer_last_name, customer_email,
                   customer_country, customer_city, customer_street, customer_registered_at,
                   product_id, product_name, product_category, product_supplier, product_stock,
                   quantity, unit_price)
SELECT $1::bigint, $2::smallint, localtimestamp, 'new',
       c.customer_id, c.customer_first_name, c.customer_last_name, c.customer_email,
       c.customer_country, c.customer_city, c.customer_street, c.customer_registered_at,
       p.product_id, p.product_name, p.product_category, p.product_supplier, p.product_stock,
       $4::int, p.unit_price
FROM (SELECT * FROM sales WHERE customer_id = $5::int LIMIT 1) c,
     (SELECT * FROM sales WHERE product_id = $3::int LIMIT 1) p;

-- name: update_stock
-- Stan magazynowy jest zduplikowany w każdym wierszu produktu ($1 = product_id, $2 = ilość).
UPDATE sales SET product_stock = product_stock - $2::int WHERE product_id = $1::int;

-- name: check
-- Odcisk zawartości (identyczny we wszystkich wariantach): liczba pozycji, przychód i skrót danych.
SELECT count(*) AS lines, sum(quantity * unit_price) AS revenue,
       md5(string_agg(order_id || ':' || line_no || ':' || customer_email || ':' || product_category || ':' || customer_country,
                      ',' ORDER BY order_id, line_no)) AS digest
FROM sales;

-- name: cleanup
-- Usuwa zamówienia utworzone przez obciążenie.
DELETE FROM sales WHERE order_id >= {generated_base};
