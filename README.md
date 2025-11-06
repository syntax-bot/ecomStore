C Product Database Server

This is a high-performance, multi-threaded TCP server written in C. It serves as a backend for a product inventory system, providing a JSON-based API to interact with a PostgreSQL database.

Features

Multi-Threaded: Uses a thread pool (pthread) to handle multiple client connections concurrently.

Non-blocking I/O: Uses a circular queue to pass new connections from the main thread to worker threads.

JSON API: Accepts and returns JSON objects for all database operations.

PostgreSQL Backend: Connects to a PostgreSQL database for persistent storage.

In-Memory Caching: Implements a thread-safe LRU (Least Recently Used) cache to reduce database load on frequent GET requests.

API Endpoints

The server accepts a single JSON object per request. The object must have a type and a payload.

Note: For consistency, all values inside the payload (including id, price, and count) must be sent as strings.

1. UPSERT (Create/Update)

Creates a new product or updates an existing one if the id already exists.

Request:

{"type":"UPSERT","payload":{"id":"101","price":"19.99","count":"50","description":"A test product"}}


Success Response:

{"status":"ok","id_processed":"101"}


2. GET (Read)

Retrieves a single product by its id. This request hits the cache first.

Request:

{"type":"GET","payload":{"id":"101"}}


Success Response:

{"status":"ok","product":{"id":101,"price":19.99,"count":50,"description":"A test product"}}


3. DELETE

Deletes a product by its id.

Request:

{"type":"DELETE","payload":{"id":"101"}}


Success Response:

{"status":"ok","deleted_id":"101"}


4. QUERY (By Count)

Retrieves all products with a count less than the specified value.

Request:

{"type":"QUERY","payload":{"count":"75"}}


Success Response:

{"status":"ok","count":3,"products":[{"id":1, "price":...}, {"id":5, "price":...}, ...]}


Setup and Installation

This guide assumes a Fedora-based system (dnf).

1. Install System Dependencies

You need gcc, make, the PostgreSQL development libraries, and the json-c development libraries.

# Update package manager
sudo dnf update

# Install build tools
sudo dnf install gcc make

# Install PostgreSQL server and C development files
sudo dnf install postgresql-server postgresql-devel

# Install json-c development files
sudo dnf install json-c-devel


2. Set Up the PostgreSQL Database

Step A: Initialize and Start the Service

# This creates the data directories and default config
sudo postgresql-setup --initdb

# Start the service
sudo systemctl start postgresql

# (Recommended) Enable the service to start automatically on boot
sudo systemctl enable postgresql


Step B: Create Your User and Database

# 1. Log in as the 'postgres' admin
sudo -u postgres psql

-- 2. Create the database
CREATE DATABASE store_db;

-- 3. Create your user and password
CREATE USER owner WITH PASSWORD 'owner1234';

-- 4. Give your user privileges on the new database
GRANT ALL PRIVILEGES ON DATABASE store_db TO owner;

-- 5. Exit psql
\q


Step C: Configure Authentication (pg_hba.conf)

By default, PostgreSQL uses ident authentication, which won't work with our C server. We must change it to md5 (password).

# 1. Open the configuration file in a text editor
sudo nano /var/lib/pgsql/data/pg_hba.conf

# 2. Find these lines (near the bottom):
local   all             all                                     ident
host    all             all             127.0.0.1/32            ident
host    all             all             ::1/128                 ident

# 3. Change "ident" to "md5" for all three lines:
local   all             all                                     md5
host    all             all             127.0.0.1/32            md5
host    all             all             ::1/128                 md5

# 4. Save the file and restart the PostgreSQL service
sudo systemctl restart postgresql


Step D: Create the products Table

# 1. Log in as the new user. It will now ask for your password ('owner1234').
psql -U owner -d store_db -h localhost

-- 2. Paste this SQL command to create the table
CREATE TABLE products (
    id            INT PRIMARY KEY NOT NULL,
    price         DECIMAL(12, 2) NOT NULL,
    count         INTEGER NOT NULL,
    description   TEXT
);

-- 3. Grant your user full permissions on this table and schema
GRANT ALL ON TABLE products TO owner;
GRANT ALL ON SCHEMA public TO owner;

-- 4. Exit psql
\q


3. Set Up the Application

Step A: Create the .env File

Create a file named .env in the root of the project directory. Copy and paste the following, using the database credentials you just created.

# .env file

# Database connection URL
STORESEVER_DB_URL="postgresql://owner:owner1234@localhost:5432/store_db"

# Port for the C server to listen on
STORESERVER_PORT="8080"


Step B: Compile the Server

The included Makefile handles all compilation.

make


Running the Server

The Makefile includes a run command that will load the .env file and start the server.

make run


You should see the following output:

Loading environment variables from .env and starting server...
Successfully connected to PostgreSQL.
In-memory cache initialized (size: 1000, bukkets: 997).
COMMON POOL for new connections initialized.
8 WORKER THREADS CREATED.
SERVER STARTED LISTENING ON 0.0.0.0:8080


Testing the Server

1. Interactive Test Client

This project includes an interactive client for manual testing.

# 1. (In a new terminal) Compile the client
make client

# 2. Run the client
./client


The client will connect and show a Enter JSON > prompt. You can paste any of the API endpoint JSON objects to test the server. Type exit or quit to close the client.