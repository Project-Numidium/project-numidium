declare extern type PotionRecord extends ItemRecord with
    read Effects: {RecordEffect}
    read AutoCalculate: boolean
end
