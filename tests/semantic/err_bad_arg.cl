class Main inherits IO {
    add_one(x : Int) : Int { x + 1 };
    main() : Int { add_one("not_an_int") };
};
