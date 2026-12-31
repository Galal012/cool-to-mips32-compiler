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

    set_cell(r : Int, c : Int, val : Int) : SELF_TYPE {
        {
            curr[r * cols + c] <- val;
            self;
        }
    };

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
        let g : GameOfLife <- (new GameOfLife).init(5, 5) in {
            -- Horizontal Blinker at row 2, cols 1..3
            g.set_cell(2, 1, 1).set_cell(2, 2, 1).set_cell(2, 3, 1);

            g.display(0);
            g.step().display(1);
            g.step().display(2);
        }
    };
};
