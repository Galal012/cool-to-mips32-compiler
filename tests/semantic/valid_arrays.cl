class GridHelper {
    make_grid(w : Int, h : Int) : Int[] {
        new Int[w * h]
    };
};

class Main inherits IO {
    grid : Int[];

    main() : Object {
        let helper : GridHelper <- new GridHelper,
            w : Int <- 4,
            h : Int <- 4,
            i : Int <- 0
        in {
            grid <- helper.make_grid(w, h);
            while i < grid.length() loop {
                grid[i] <- grid[0] <- 1 + 2 * 3;
                if ~grid[i] + 1 <= 0 then
                    grid[i] <- 0
                else
                    grid[i] <- 1
                fi;
                if not grid[i] < 0 then
                    out_string("Cell \"ok\"\a\n")
                else
                    out_string("Bad\n")
                fi;
                i <- i + 1;
            } pool;
            let idx : Int <- 2 in grid[idx] + grid[idx - 1] * 2;
        }
    };
};
