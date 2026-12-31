class GameOfLife inherits IO {
    rows : Int;
    cols : Int;
    curr : Int[];
    next : Int[];

    init(r : Int, c : Int) : SELF_TYPE {
        {
            rows <- r;
            cols <- c;
            curr <- new Int[r * c];
            next <- new Int[r * c];
            self;
        }
    };

    -- COOL has no `%` operator; compute remainder via integer division
    mod(a : Int, b : Int) : Int {
        a - (a / b) * b
    };

    -- Safely normalize any 32-bit signed CLI seed into [1, 65536]
    normalize_seed(s : Int) : Int {
        let r : Int <- mod(s, 65537) in {
            if r < 0 then r <- r + 65537 else self fi;
            if r = 0 then r <- 1 else self fi;
            r;
        }
    };

    -- Overflow-safe 32-bit LCG: max(65536 * 75 + 74) = 4,915,274 << 2^31 - 1
    next_rand(state : Int) : Int {
        mod(state * 75 + 74, 65537)
    };

    -- Populate ~40% of cells as live using CLI seed
    seed_random(seed_in : Int) : SELF_TYPE {
        let state : Int <- normalize_seed(seed_in),
            i : Int <- 0,
            total : Int <- rows * cols
        in {
            -- Warm up LCG so adjacent small seeds diverge immediately
            state <- next_rand(next_rand(next_rand(state)));
            while i < total loop {
                state <- next_rand(state);
                if mod(state, 10) < 4 then
                    curr[i] <- 1
                else
                    curr[i] <- 0
                fi;
                i <- i + 1;
            } pool;
            self;
        }
    };

    set_cell(r : Int, c : Int, val : Int) : SELF_TYPE {
        {
            curr[r * cols + c] <- val;
            self;
        }
    };

    -- Bounded grid lookup: out-of-bounds cells are dead (0)
    cell_at(r : Int, c : Int) : Int {
        if r < 0 then 0
        else if rows <= r then 0
        else if c < 0 then 0
        else if cols <= c then 0
        else curr[r * cols + c]
        fi fi fi fi
    };

    count_neighbors(r : Int, c : Int) : Int {
        cell_at(r - 1, c - 1) + cell_at(r - 1, c) + cell_at(r - 1, c + 1)
        + cell_at(r, c - 1)                       + cell_at(r, c + 1)
        + cell_at(r + 1, c - 1) + cell_at(r + 1, c) + cell_at(r + 1, c + 1)
    };

    count_live() : Int {
        let i : Int <- 0, total : Int <- rows * cols, acc : Int <- 0 in {
            while i < total loop {
                acc <- acc + curr[i];
                i <- i + 1;
            } pool;
            acc;
        }
    };

    -- Exact Conway's Game of Life transition (double-buffered)
    step() : SELF_TYPE {
        let r : Int <- 0, c : Int <- 0, idx : Int <- 0, n : Int <- 0 in {
            while r < rows loop {
                c <- 0;
                while c < cols loop {
                    idx <- r * cols + c;
                    n <- count_neighbors(r, c);
                    if curr[idx] = 1 then
                        if n = 2 then
                            next[idx] <- 1
                        else if n = 3 then
                            next[idx] <- 1
                        else
                            next[idx] <- 0
                        fi fi
                    else
                        if n = 3 then
                            next[idx] <- 1
                        else
                            next[idx] <- 0
                        fi
                    fi;
                    c <- c + 1;
                } pool;
                r <- r + 1;
            } pool;

            -- O(1) buffer swap so `curr` is never mutated mid-generation
            let tmp : Int[] <- curr in {
                curr <- next;
                next <- tmp;
            };
            self;
        }
    };

    print_border() : SELF_TYPE {
        let i : Int <- 0 in {
            out_string("+");
            while i < cols * 2 + 1 loop {
                out_string("-");
                i <- i + 1;
            } pool;
            out_string("+\n");
            self;
        }
    };

    display(gen : Int) : SELF_TYPE {
        let r : Int <- 0, c : Int <- 0 in {
            out_string("=== Generation ");
            out_int(gen);
            out_string(" (Live: ");
            out_int(count_live());
            out_string(") ===\n");
            print_border();
            while r < rows loop {
                out_string("| ");
                c <- 0;
                while c < cols loop {
                    if curr[r * cols + c] = 1 then
                        out_string("# ")
                    else
                        out_string(". ")
                    fi;
                    c <- c + 1;
                } pool;
                out_string("|\n");
                r <- r + 1;
            } pool;
            print_border();
            self;
        }
    };
};

class Main inherits IO {
    main() : Object {
        let game : GameOfLife <- (new GameOfLife).init(10, 10),
            seed : Int <- 0,
            gen : Int <- 0
        in {
            out_string("Enter random seed:\n");
            seed <- in_int();
            game.seed_random(seed);

            while gen <= 5 loop {
                game.display(gen);
                if gen < 5 then
                    game.step()
                else
                    self
                fi;
                gen <- gen + 1;
            } pool;
        }
    };
};