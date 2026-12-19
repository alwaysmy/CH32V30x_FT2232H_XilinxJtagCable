`timescale 1ns / 1ps

module top (
    input wire dummy_unused
);
    wire cfgmclk_raw;
    wire clk_cfg;

    STARTUPE2 #(
        .PROG_USR("FALSE"),
        .SIM_CCLK_FREQ(0.0)
    ) u_startupe2 (
        .CFGCLK    (),
        .CFGMCLK   (cfgmclk_raw),
        .EOS       (),
        .PREQ      (),
        .CLK       (1'b0),
        .GSR       (1'b0),
        .GTS       (1'b0),
        .KEYCLEARB (1'b1),
        .PACK      (1'b0),
        .USRCCLKO  (1'b0),
        .USRCCLKTS (1'b1),
        .USRDONEO  (1'b1),
        .USRDONETS (1'b1)
    );

    BUFG u_bufg (
        .I (cfgmclk_raw),
        .O (clk_cfg)
    );

    reg [31:0] cnt = 32'd0;
    always @(posedge clk_cfg) begin
        cnt <= cnt + 32'd1;
    end

    wire [7:0]  vio_out;
    wire [31:0] vio_in = {cnt[23:0], vio_out};

    vio_0 u_vio (
        .clk        (clk_cfg),
        .probe_in0  (vio_in),
        .probe_out0 (vio_out)
    );

    ila_0 u_ila (
        .clk    (clk_cfg),
        .probe0 (cnt),
        .probe1 (vio_out)
    );
endmodule
