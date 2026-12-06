-- Generator danych sklepu: wypełnia schemat nf3 (źródło dla pozostałych wariantów).
-- Pierwsze wiersze faktów pokrywają kolejne klienty, produkty i miasta, aby wariant płaski (1NF)
-- zawierał pełny komplet danych słownikowych.
SET search_path = nf3;

INSERT INTO countries
SELECT g, 'Country-' || lpad(g::text, 2, '0') FROM generate_series(1, {countries}) g;

INSERT INTO cities
SELECT g, (g - 1) / ({cities} / {countries}) + 1, 'City-' || lpad(g::text, 3, '0')
FROM generate_series(1, {cities}) g;

INSERT INTO categories
SELECT g, 'Category-' || lpad(g::text, 2, '0') FROM generate_series(1, {categories}) g;

INSERT INTO suppliers
SELECT g, 'Supplier-' || lpad(g::text, 2, '0') FROM generate_series(1, {suppliers}) g;

INSERT INTO order_statuses VALUES (1, 'new'), (2, 'paid'), (3, 'shipped'), (4, 'delivered'), (5, 'cancelled');

INSERT INTO customers
SELECT g,
       (ARRAY['Anna','Jan','Piotr','Maria','Tomasz','Ewa','Paweł','Agnieszka','Marek','Katarzyna',
              'Adam','Joanna','Michał','Magdalena','Krzysztof','Barbara','Marcin','Monika','Łukasz','Karolina'])[1 + floor(random() * 20)::int],
       (ARRAY['Nowak','Kowalski','Wiśniewski','Wójcik','Kowalczyk','Kamiński','Lewandowski','Zieliński',
              'Szymański','Woźniak','Dąbrowski','Kozłowski','Jankowski','Mazur','Kwiatkowski','Krawczyk',
              'Piotrowski','Grabowski','Pawłowski','Michalski'])[1 + floor(random() * 20)::int],
       'customer' || g || '@example.com',
       CASE WHEN g <= {cities} THEN g ELSE 1 + floor(random() * {cities})::int END,
       (1 + floor(random() * 200))::int || ' Main Street',
       timestamp '2020-01-01' + floor(random() * 1825 * 86400) * interval '1 second'
FROM generate_series(1, {customers}) g;

INSERT INTO products
SELECT g,
       CASE WHEN g <= {categories} THEN g ELSE 1 + floor(random() * {categories})::int END,
       CASE WHEN g <= {suppliers} THEN g ELSE 1 + floor(random() * {suppliers})::int END,
       (ARRAY['Classic','Modern','Compact','Premium','Eco','Smart','Basic','Pro','Mini','Ultra'])[1 + floor(random() * 10)::int]
         || ' ' ||
       (ARRAY['Lamp','Chair','Table','Bottle','Backpack','Mug','Phone','Watch','Keyboard','Notebook'])[1 + floor(random() * 10)::int]
         || ' ' || g,
       round((1.99 + random() * 497.99)::numeric, 2),
       floor(random() * 1001)::int
FROM generate_series(1, {products}) g;

INSERT INTO orders
SELECT g,
       CASE WHEN g <= {customers} THEN g ELSE 1 + floor(random() * {customers})::int END,
       1 + floor(random() * 5)::int,
       timestamp '2023-01-01' + floor(random() * 1095 * 86400) * interval '1 second'
FROM generate_series(1, {orders}) g;

INSERT INTO order_items
SELECT x.order_id, x.line_no, x.product_id, x.quantity,
       round((p.unit_price * (90 + floor(random() * 21)) / 100)::numeric, 2)
FROM (SELECT o.order_id, l AS line_no,
             CASE WHEN l = 1 AND o.order_id <= {products} THEN o.order_id::int
                  ELSE 1 + floor(random() * {products})::int END AS product_id,
             1 + floor(random() * 5)::int AS quantity
      FROM (SELECT order_id, 1 + floor(random() * 5)::int AS lines FROM orders) o
      CROSS JOIN LATERAL generate_series(1, o.lines) l) x
JOIN products p ON p.product_id = x.product_id;
